#ifndef GAME_CLIENT_COMPONENTS_SAGUAS_UPDATE_H
#define GAME_CLIENT_COMPONENTS_SAGUAS_UPDATE_H

#include <base/hash.h>

#include <game/client/component.h>

#include <memory>
#include <string>
#include <vector>

class IHttpRequest;
class IJob;

/* Keeps the client up to date. Every release on GitHub has an update.json with
 * the files of that version. Files that are different here are downloaded in the
 * background, checked and then swapped, the new version runs from the next
 * start on. The DDNet updater is not used, it would install the normal DDNet. */
class CSaguasUpdate : public CComponent
{
public:
	enum class EState
	{
		IDLE,
		CHECKING,
		COMPARING,
		DOWNLOADING,
		READY, // installed, waiting for a restart
		FAILED, // there is a new version, but it could not be installed
	};

	CSaguasUpdate() = default;
	~CSaguasUpdate() override;
	int Sizeof() const override { return sizeof(*this); }

	CSaguasUpdate(const CSaguasUpdate &) = delete;
	CSaguasUpdate &operator=(const CSaguasUpdate &) = delete;

	void OnInit() override;
	void OnUpdate() override;

	EState State() const { return m_State; }
	const char *NewVersion() const { return m_aVersion; }
	int Progress() const;
	void OpenDownloadPage();

	struct SFile
	{
		std::string m_Path; // where it belongs, relative to the client
		std::string m_Name; // name in the release
		SHA256_DIGEST m_Sha256;
		int64_t m_Size;
	};

private:
	void Check();
	bool ParseManifest();
	void Compare();
	void DownloadNext();
	bool Install();
	void Fail(const char *pReason);
	std::shared_ptr<IHttpRequest> Request(const char *pPath, int64_t MaxSize);

	EState m_State = EState::IDLE;
	char m_aVersion[32] = "";
	int64_t m_NextCheck = 0;
	std::shared_ptr<IHttpRequest> m_pRequest;
	std::shared_ptr<IJob> m_pCompareJob;
	std::vector<SFile> m_vFiles;
	size_t m_Current = 0;
};

#endif
