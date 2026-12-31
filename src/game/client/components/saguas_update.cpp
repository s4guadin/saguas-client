/* Updates the client from the releases on GitHub. */

#include "saguas_update.h"

#include <base/fs.h>
#include <base/log.h>
#include <base/str.h>
#include <base/time.h>

#include <engine/client.h>
#include <engine/engine.h>
#include <engine/http.h>
#include <engine/shared/config.h>
#include <engine/shared/jobs.h>
#include <engine/shared/json.h>
#include <engine/storage.h>

#include <game/client/gameclient.h>
#include <game/version.h>

#include <algorithm>
#include <cstdio>

namespace
{
	constexpr const char *RELEASES_URL = "https://github.com/s4guadin/saguas-client/releases";
	constexpr const char *CLIENT_FILE = "DDNet.exe";
	constexpr int CHECK_SECONDS = 60 * 60;
	constexpr int MAX_FILES = 64;
	constexpr int64_t MAX_FILE_SIZE = 64 * 1024 * 1024;
	constexpr int64_t MANIFEST_SIZE = 64 * 1024;

	const char *BaseUrl()
	{
		// Another address is only accepted on this computer, for tests.
		return str_startswith(g_Config.m_SgUpdateTestUrl, "http://127.0.0.1:") != nullptr ? g_Config.m_SgUpdateTestUrl : RELEASES_URL;
	}

	bool ParseVersion(const char *pVersion, int (&aParts)[3])
	{
		char Rest;
		return str_length(pVersion) < 16 && pVersion[0] >= '0' && pVersion[0] <= '9' &&
		       sscanf(pVersion, "%d.%d.%d%c", &aParts[0], &aParts[1], &aParts[2], &Rest) == 3 &&
		       aParts[0] >= 0 && aParts[1] >= 0 && aParts[2] >= 0;
	}

	bool IsNewer(const char *pVersion)
	{
		int aNew[3], aOwn[3];
		return ParseVersion(pVersion, aNew) && ParseVersion(SAGUAS_VERSION, aOwn) &&
		       std::lexicographical_compare(std::begin(aOwn), std::end(aOwn), std::begin(aNew), std::end(aNew));
	}

	bool IsSafeName(const char *pName, bool AllowFolders)
	{
		if(pName[0] == '\0' || pName[0] == '/' || pName[0] == '.' || str_length(pName) > 128 || str_find(pName, "..") != nullptr)
			return false;
		for(const char *p = pName; *p; p++)
		{
			const bool Ok = (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') ||
					*p == '.' || *p == '_' || *p == '-' || (AllowFolders && *p == '/');
			if(!Ok)
				return false;
		}
		return true;
	}

	// Only the client itself, its libraries and its data. Never anything else.
	bool IsAllowedPath(const char *pPath)
	{
		if(!IsSafeName(pPath, true))
			return false;
		if(str_find(pPath, "/") == nullptr)
			return str_comp(pPath, CLIENT_FILE) == 0 || str_endswith(pPath, ".dll") != nullptr;
		return str_startswith(pPath, "data/") != nullptr;
	}

	std::string BinaryPath(IStorage *pStorage, const char *pFormat, const char *pName)
	{
		char aFile[256];
		str_format(aFile, sizeof(aFile), pFormat, pName);
		char aPath[IO_MAX_PATH_LENGTH];
		pStorage->GetBinaryPathAbsolute(aFile, aPath, sizeof(aPath));
		return aPath;
	}

	// Leaves only the files that are different here.
	class CCompareJob : public IJob
	{
		IStorage *m_pStorage;
		void Run() override
		{
			std::erase_if(m_vFiles, [this](const CSaguasUpdate::SFile &File) {
				SHA256_DIGEST Sha256;
				return m_pStorage->CalculateHashes(BinaryPath(m_pStorage, "%s", File.m_Path.c_str()).c_str(), IStorage::TYPE_ABSOLUTE, &Sha256) &&
				       Sha256 == File.m_Sha256;
			});
		}

	public:
		std::vector<CSaguasUpdate::SFile> m_vFiles;
		CCompareJob(IStorage *pStorage, std::vector<CSaguasUpdate::SFile> vFiles) :
			m_pStorage(pStorage), m_vFiles(std::move(vFiles)) {}
	};
} // namespace

CSaguasUpdate::~CSaguasUpdate()
{
	if(m_pRequest)
		m_pRequest->Abort();
}

void CSaguasUpdate::OnInit()
{
	// The replaced files were in use until the client was closed.
	const std::string Folder = BinaryPath(Storage(), "%s", "update/old");
	std::vector<std::string> vOld;
	fs_listdir(
		Folder.c_str(), [](const char *pName, int IsDir, int, void *pUser) {
			if(!IsDir)
				static_cast<std::vector<std::string> *>(pUser)->emplace_back(pName);
			return 0;
		},
		0, &vOld);
	for(const std::string &Name : vOld)
		(void)fs_remove((Folder + "/" + Name).c_str());
}

std::shared_ptr<IHttpRequest> CSaguasUpdate::Request(const char *pPath, int64_t MaxSize)
{
	char aUrl[512];
	str_format(aUrl, sizeof(aUrl), "%s/%s", BaseUrl(), pPath);
	std::shared_ptr<IHttpRequest> pRequest = HttpGet(aUrl);
	pRequest->Timeout(CTimeout{10000, 0, 500, 20});
	pRequest->MaxResponseSize(MaxSize);
	pRequest->LogProgress(HTTPLOG::NONE);
	pRequest->SkipByFileTime(false);
	pRequest->AllowHttp(BaseUrl() != RELEASES_URL);
	return pRequest;
}

void CSaguasUpdate::OnUpdate()
{
#if defined(CONF_FAMILY_WINDOWS)
	switch(m_State)
	{
	case EState::IDLE:
	case EState::FAILED:
		// Never starts during a game, the download would be felt there.
		if(g_Config.m_SgAutoUpdate != 0 && Client()->State() == IClient::STATE_OFFLINE && time_get() >= m_NextCheck)
			Check();
		break;
	case EState::CHECKING:
		if(!m_pRequest->Done())
			break;
		if(ParseManifest())
			Compare();
		else
			m_State = EState::IDLE;
		m_pRequest.reset();
		break;
	case EState::COMPARING:
		if(!m_pCompareJob->Done())
			break;
		m_vFiles = std::move(std::static_pointer_cast<CCompareJob>(m_pCompareJob)->m_vFiles);
		m_pCompareJob.reset();
		m_Current = 0;
		if(m_vFiles.empty())
			m_State = EState::READY; // another window of the client was faster
		else
			DownloadNext();
		break;
	case EState::DOWNLOADING:
		if(!m_pRequest->Done())
			break;
		if(m_pRequest->State() != EHttpState::DONE)
		{
			m_pRequest.reset();
			Fail("download failed");
			break;
		}
		m_pRequest.reset();
		m_Current++;
		if(m_Current < m_vFiles.size())
			DownloadNext();
		else if(Install())
		{
			log_info("saguas-update", "version %s installed, it runs from the next start on", m_aVersion);
			m_State = EState::READY;
		}
		else
			Fail("could not replace the files");
		break;
	case EState::READY:
		break;
	}
#endif
}

void CSaguasUpdate::Check()
{
	m_NextCheck = time_get() + CHECK_SECONDS * time_freq();
	m_pRequest = Request("latest/download/update.json", MANIFEST_SIZE);
	m_pRequest->WriteToMemory();
	GameClient()->Http()->Run(m_pRequest);
	m_State = EState::CHECKING;
}

bool CSaguasUpdate::ParseManifest()
{
	json_value *pJson = m_pRequest->State() == EHttpState::DONE ? m_pRequest->ResultJson() : nullptr;
	if(pJson == nullptr)
		return false;

	const auto Parse = [&]() {
		if(pJson->type != json_object)
			return false;
		const json_value *pVersion = json_object_get(pJson, "version");
		const json_value *pFiles = json_object_get(pJson, "files");
		if(pVersion->type != json_string || !IsNewer(json_string_get(pVersion)))
			return false;
		if(pFiles->type != json_array || json_array_length(pFiles) == 0 || json_array_length(pFiles) > MAX_FILES)
			return false;

		std::vector<SFile> vFiles;
		bool HasClient = false;
		for(int i = 0; i < json_array_length(pFiles); i++)
		{
			const json_value *pFile = json_array_get(pFiles, i);
			if(pFile->type != json_object)
				return false;
			const json_value *pPath = json_object_get(pFile, "path");
			const json_value *pName = json_object_get(pFile, "name");
			const json_value *pSha256 = json_object_get(pFile, "sha256");
			const json_value *pSize = json_object_get(pFile, "size");
			SFile File;
			if(pPath->type != json_string || pName->type != json_string || pSha256->type != json_string || pSize->type != json_integer ||
				!IsAllowedPath(json_string_get(pPath)) || !IsSafeName(json_string_get(pName), false) ||
				sha256_from_str(&File.m_Sha256, json_string_get(pSha256)) != 0 ||
				pSize->u.integer <= 0 || pSize->u.integer > MAX_FILE_SIZE)
			{
				log_error("saguas-update", "the list of files is not valid");
				return false;
			}
			File.m_Path = json_string_get(pPath);
			File.m_Name = json_string_get(pName);
			File.m_Size = pSize->u.integer;
			if(std::any_of(vFiles.begin(), vFiles.end(), [&](const SFile &Other) { return str_comp_nocase(Other.m_Name.c_str(), File.m_Name.c_str()) == 0 || str_comp_nocase(Other.m_Path.c_str(), File.m_Path.c_str()) == 0; }))
				return false;
			HasClient |= File.m_Path == CLIENT_FILE;
			vFiles.push_back(std::move(File));
		}
		if(!HasClient)
			return false;
		// The client goes last, so that it is only replaced when all the rest worked.
		std::stable_partition(vFiles.begin(), vFiles.end(), [](const SFile &File) { return File.m_Path != CLIENT_FILE; });
		m_vFiles = std::move(vFiles);
		str_copy(m_aVersion, json_string_get(pVersion));
		return true;
	};
	const bool Result = Parse();
	json_value_free(pJson);
	return Result;
}

void CSaguasUpdate::Compare()
{
	m_pCompareJob = std::make_shared<CCompareJob>(Storage(), m_vFiles);
	Engine()->AddJob(m_pCompareJob);
	m_State = EState::COMPARING;
}

void CSaguasUpdate::DownloadNext()
{
	const SFile &File = m_vFiles[m_Current];
	char aPath[256];
	str_format(aPath, sizeof(aPath), "download/v%s/%s", m_aVersion, File.m_Name.c_str());
	m_pRequest = Request(aPath, File.m_Size);
	// This type means relative to the client here, see IHttpRequest::WriteToFile.
	m_pRequest->WriteToFile(Storage(), ("update/" + File.m_Name).c_str(), IStorage::TYPE_ABSOLUTE);
	m_pRequest->ExpectSha256(File.m_Sha256);
	GameClient()->Http()->Run(m_pRequest);
	m_State = EState::DOWNLOADING;
}

bool CSaguasUpdate::Install()
{
	// Windows allows moving a program that is running, but not deleting it.
	struct SMoved
	{
		std::string m_New, m_Target, m_Old;
		bool m_HadOld;
	};
	std::vector<SMoved> vMoved;
	bool Success = true;
	for(const SFile &File : m_vFiles)
	{
		SMoved Move{BinaryPath(Storage(), "update/%s", File.m_Name.c_str()), BinaryPath(Storage(), "%s", File.m_Path.c_str()), BinaryPath(Storage(), "update/old/%s", File.m_Name.c_str()), false};
		Success = fs_makedir_rec_for(Move.m_Old.c_str()) == 0 && fs_makedir_rec_for(Move.m_Target.c_str()) == 0;
		if(Success && fs_is_file(Move.m_Target.c_str()))
		{
			Success = fs_rename(Move.m_Target.c_str(), Move.m_Old.c_str()) == 0;
			Move.m_HadOld = Success;
		}
		if(Success && fs_rename(Move.m_New.c_str(), Move.m_Target.c_str()) != 0)
		{
			if(Move.m_HadOld)
				(void)fs_rename(Move.m_Old.c_str(), Move.m_Target.c_str());
			Success = false;
		}
		if(!Success)
			break;
		vMoved.push_back(std::move(Move));
	}
	if(Success)
		return true;

	for(auto Move = vMoved.rbegin(); Move != vMoved.rend(); ++Move)
	{
		(void)fs_rename(Move->m_Target.c_str(), Move->m_New.c_str());
		if(Move->m_HadOld)
			(void)fs_rename(Move->m_Old.c_str(), Move->m_Target.c_str());
	}
	return false;
}

void CSaguasUpdate::Fail(const char *pReason)
{
	log_error("saguas-update", "version %s was not installed: %s", m_aVersion, pReason);
	for(const SFile &File : m_vFiles)
	{
		const std::string Path = BinaryPath(Storage(), "update/%s", File.m_Name.c_str());
		if(fs_is_file(Path.c_str()))
			(void)fs_remove(Path.c_str());
	}
	m_State = EState::FAILED;
}

int CSaguasUpdate::Progress() const
{
	if(m_State != EState::DOWNLOADING)
		return 0;
	int64_t Total = 0, Done = 0;
	for(size_t i = 0; i < m_vFiles.size(); i++)
	{
		Total += m_vFiles[i].m_Size;
		if(i < m_Current)
			Done += m_vFiles[i].m_Size;
	}
	if(m_pRequest)
		Done += std::clamp<int64_t>((int64_t)m_pRequest->Current(), 0, m_vFiles[m_Current].m_Size);
	return Total > 0 ? (int)(Done * 100 / Total) : 0;
}

void CSaguasUpdate::OpenDownloadPage()
{
	Client()->ViewLink("https://github.com/s4guadin/saguas-client/releases/latest");
}
