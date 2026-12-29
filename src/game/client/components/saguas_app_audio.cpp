#include "saguas_app_audio.h"

#include <base/detect.h>
#include <base/log.h>
#include <base/str.h>

#if defined(CONF_FAMILY_WINDOWS)
// Process loopback and app ids need newer declarations than the client targets.
// Newer functions are loaded at runtime.
#undef _WIN32_WINNT
#undef WINVER
#undef NTDDI_VERSION
#undef NOGDI // mmreg.h needs BITMAPINFOHEADER
#define _WIN32_WINNT 0x0A00
#define WINVER 0x0A00
#define NTDDI_VERSION 0x0A000000
#include <windows.h>

#include <audioclient.h>
#include <audiopolicy.h>
#include <mmdeviceapi.h>
#include <objidl.h>

#include <atomic>
#include <cctype>
#include <iterator>
#include <string>

namespace
{
	// audioclientactivationparams.h is missing in MinGW.
	struct SProcessLoopbackParams
	{
		INT32 m_ActivationType; // 1 = process loopback
		DWORD m_ProcessId;
		INT32 m_Mode; // 0 = only this process and its children
	};
	constexpr const wchar_t *PROCESS_LOOPBACK_DEVICE = L"VAD\\Process_Loopback";

	template<typename T>
	void SafeRelease(T *&pObject)
	{
		if(pObject != nullptr)
			pObject->Release();
		pObject = nullptr;
	}

	class CActivateHandler final : public IActivateAudioInterfaceCompletionHandler, public IAgileObject
	{
	public:
		CActivateHandler() :
			m_Event(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {}
		virtual ~CActivateHandler() { CloseHandle(m_Event); }

		HRESULT STDMETHODCALLTYPE QueryInterface(REFIID Iid, void **ppObject) override
		{
			if(IsEqualGUID(Iid, __uuidof(IUnknown)) || IsEqualGUID(Iid, __uuidof(IActivateAudioInterfaceCompletionHandler)))
				*ppObject = static_cast<IActivateAudioInterfaceCompletionHandler *>(this);
			else if(IsEqualGUID(Iid, __uuidof(IAgileObject)))
				*ppObject = static_cast<IAgileObject *>(this);
			else
			{
				*ppObject = nullptr;
				return E_NOINTERFACE;
			}
			AddRef();
			return S_OK;
		}
		ULONG STDMETHODCALLTYPE AddRef() override { return ++m_References; }
		ULONG STDMETHODCALLTYPE Release() override
		{
			const ULONG Left = --m_References;
			if(Left == 0)
				delete this;
			return Left;
		}
		HRESULT STDMETHODCALLTYPE ActivateCompleted(IActivateAudioInterfaceAsyncOperation *) override
		{
			SetEvent(m_Event);
			return S_OK;
		}
		bool Wait(DWORD TimeoutMs) const { return WaitForSingleObject(m_Event, TimeoutMs) == WAIT_OBJECT_0; }

	private:
		HANDLE m_Event;
		std::atomic<ULONG> m_References{1};
	};

	std::string ToLowerUtf8(const wchar_t *pText)
	{
		char aBuf[1024];
		if(WideCharToMultiByte(CP_UTF8, 0, pText, -1, aBuf, sizeof(aBuf), nullptr, nullptr) <= 0)
			return "";
		std::string Out = aBuf;
		for(char &c : Out)
			c = (char)tolower((unsigned char)c);
		return Out;
	}

	std::string FileStem(std::string Path)
	{
		const size_t Slash = Path.find_last_of("\\/");
		if(Slash != std::string::npos)
			Path.erase(0, Slash + 1);
		if(Path.size() > 4 && Path.compare(Path.size() - 4, 4, ".exe") == 0)
			Path.erase(Path.size() - 4);
		return Path;
	}

	bool ProcessMatches(DWORD ProcessId, const std::string &AppId)
	{
		const HANDLE Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, ProcessId);
		if(Process == nullptr)
			return false;

		// Store apps carry the same id as their media session.
		using FGetAppId = LONG(WINAPI *)(HANDLE, UINT32 *, PWSTR);
		static const FGetAppId s_pfnGetAppId = (FGetAppId)(void *)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetApplicationUserModelId");
		wchar_t aBuf[1024];
		UINT32 IdLength = std::size(aBuf);
		bool Matches = s_pfnGetAppId != nullptr && s_pfnGetAppId(Process, &IdLength, aBuf) == ERROR_SUCCESS && ToLowerUtf8(aBuf) == AppId;

		DWORD PathLength = std::size(aBuf);
		if(!Matches && QueryFullProcessImageNameW(Process, 0, aBuf, &PathLength))
		{
			const std::string Stem = FileStem(ToLowerUtf8(aBuf));
			const std::string AppStem = FileStem(AppId);
			// Firefox uses the hash of its folder as id.
			const bool Firefox = AppId == "308046b0af4a39cb" || AppId == "f0dc299d809b9700";
			// Examples: "chrome", "msedge", "spotify.exe", "spotifyab.spotifymusic_...!spotify".
			Matches = Stem == AppStem || (Firefox && Stem == "firefox") || (Stem.size() >= 4 && AppStem.find(Stem) != std::string::npos);
		}
		CloseHandle(Process);
		return Matches;
	}
} // namespace

class CSaguasAppAudio::CImpl
{
public:
	CImpl() :
		m_ComReady(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))),
		m_Event(CreateEventW(nullptr, FALSE, FALSE, nullptr))
	{
	}
	~CImpl()
	{
		Close();
		CloseHandle(m_Event);
		if(m_ComReady)
			CoUninitialize();
	}

	void Close()
	{
		if(m_pClient != nullptr)
			m_pClient->Stop();
		SafeRelease(m_pCapture);
		SafeRelease(m_pClient);
	}

	const bool m_ComReady;
	HANDLE m_Event;
	IAudioClient *m_pClient = nullptr;
	IAudioCaptureClient *m_pCapture = nullptr;
};

CSaguasAppAudio::CSaguasAppAudio() :
	m_pImpl(std::make_unique<CImpl>())
{
}

CSaguasAppAudio::~CSaguasAppAudio() = default;

unsigned long CSaguasAppAudio::FindProcess(const char *pAppId)
{
	std::string AppId = pAppId;
	for(char &c : AppId)
		c = (char)tolower((unsigned char)c);
	if(AppId.empty())
		return 0;

	IMMDeviceEnumerator *pEnumerator = nullptr;
	if(FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void **)&pEnumerator)))
		return 0;

	DWORD Found = 0;
	bool FoundActive = false;
	IMMDeviceCollection *pDevices = nullptr;
	UINT NumDevices = 0;
	if(SUCCEEDED(pEnumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &pDevices)))
		pDevices->GetCount(&NumDevices);
	for(UINT i = 0; i < NumDevices && !FoundActive; i++)
	{
		IMMDevice *pDevice = nullptr;
		IAudioSessionManager2 *pManager = nullptr;
		IAudioSessionEnumerator *pSessions = nullptr;
		int NumSessions = 0;
		if(SUCCEEDED(pDevices->Item(i, &pDevice)) &&
			SUCCEEDED(pDevice->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, (void **)&pManager)) &&
			SUCCEEDED(pManager->GetSessionEnumerator(&pSessions)))
			pSessions->GetCount(&NumSessions);
		for(int k = 0; k < NumSessions && !FoundActive; k++)
		{
			IAudioSessionControl *pControl = nullptr;
			IAudioSessionControl2 *pControl2 = nullptr;
			DWORD ProcessId = 0;
			AudioSessionState State = AudioSessionStateExpired;
			if(SUCCEEDED(pSessions->GetSession(k, &pControl)) &&
				SUCCEEDED(pControl->QueryInterface(__uuidof(IAudioSessionControl2), (void **)&pControl2)) &&
				SUCCEEDED(pControl2->GetProcessId(&ProcessId)) && SUCCEEDED(pControl2->GetState(&State)) &&
				State != AudioSessionStateExpired && ProcessId != 0 && ProcessId != GetCurrentProcessId() &&
				ProcessMatches(ProcessId, AppId))
			{
				Found = ProcessId;
				FoundActive = State == AudioSessionStateActive;
			}
			SafeRelease(pControl2);
			SafeRelease(pControl);
		}
		SafeRelease(pSessions);
		SafeRelease(pManager);
		SafeRelease(pDevice);
	}
	SafeRelease(pDevices);
	SafeRelease(pEnumerator);
	return Found;
}

bool CSaguasAppAudio::Open(unsigned long ProcessId)
{
	Close();

	using FActivate = HRESULT(WINAPI *)(LPCWSTR, REFIID, PROPVARIANT *, IActivateAudioInterfaceCompletionHandler *, IActivateAudioInterfaceAsyncOperation **);
	static const HMODULE s_Module = LoadLibraryW(L"mmdevapi.dll");
	static const FActivate s_pfnActivate = s_Module != nullptr ? (FActivate)(void *)GetProcAddress(s_Module, "ActivateAudioInterfaceAsync") : nullptr;
	if(s_pfnActivate == nullptr)
		return false;

	SProcessLoopbackParams Params = {1, ProcessId, 0};
	PROPVARIANT Variant;
	ZeroMemory(&Variant, sizeof(Variant));
	Variant.vt = VT_BLOB;
	Variant.blob.cbSize = sizeof(Params);
	Variant.blob.pBlobData = (BYTE *)&Params;

	CActivateHandler *pHandler = new CActivateHandler();
	IActivateAudioInterfaceAsyncOperation *pOperation = nullptr;
	HRESULT Result = s_pfnActivate(PROCESS_LOOPBACK_DEVICE, __uuidof(IAudioClient), &Variant, pHandler, &pOperation);
	if(SUCCEEDED(Result))
	{
		IUnknown *pUnknown = nullptr;
		HRESULT ActivateResult = E_FAIL;
		Result = pHandler->Wait(3000) ? pOperation->GetActivateResult(&ActivateResult, &pUnknown) : E_FAIL;
		if(SUCCEEDED(Result))
			Result = ActivateResult;
		if(SUCCEEDED(Result))
			Result = pUnknown->QueryInterface(__uuidof(IAudioClient), (void **)&m_pImpl->m_pClient);
		SafeRelease(pUnknown);
	}
	SafeRelease(pOperation);
	pHandler->Release();

	if(SUCCEEDED(Result))
	{
		WAVEFORMATEX Format{};
		Format.wFormatTag = WAVE_FORMAT_PCM;
		Format.nChannels = 2;
		Format.nSamplesPerSec = SAMPLE_RATE;
		Format.wBitsPerSample = 16;
		Format.nBlockAlign = 4;
		Format.nAvgBytesPerSec = SAMPLE_RATE * 4;
		Result = m_pImpl->m_pClient->Initialize(AUDCLNT_SHAREMODE_SHARED,
			AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM,
			200 * 10000, 0, &Format, nullptr);
	}
	if(SUCCEEDED(Result))
		Result = m_pImpl->m_pClient->SetEventHandle(m_pImpl->m_Event);
	if(SUCCEEDED(Result))
		Result = m_pImpl->m_pClient->GetService(__uuidof(IAudioCaptureClient), (void **)&m_pImpl->m_pCapture);
	if(SUCCEEDED(Result))
		Result = m_pImpl->m_pClient->Start();
	if(FAILED(Result))
	{
		log_warn("saguas/music", "could not record the music app (error %08lx)", (unsigned long)Result);
		Close();
		return false;
	}
	return true;
}

void CSaguasAppAudio::Close()
{
	m_pImpl->Close();
}

bool CSaguasAppAudio::Read(std::vector<int16_t> &vSamples, int TimeoutMs)
{
	if(m_pImpl->m_pCapture == nullptr)
		return false;
	WaitForSingleObject(m_pImpl->m_Event, (DWORD)TimeoutMs);
	while(true)
	{
		UINT32 Frames = 0;
		if(FAILED(m_pImpl->m_pCapture->GetNextPacketSize(&Frames)))
			return false;
		if(Frames == 0)
			return true;
		BYTE *pData = nullptr;
		DWORD Flags = 0;
		if(FAILED(m_pImpl->m_pCapture->GetBuffer(&pData, &Frames, &Flags, nullptr, nullptr)))
			return false;
		if((Flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0 || pData == nullptr)
			vSamples.resize(vSamples.size() + (size_t)Frames * 2, 0);
		else
			vSamples.insert(vSamples.end(), (const int16_t *)pData, (const int16_t *)pData + (size_t)Frames * 2);
		m_pImpl->m_pCapture->ReleaseBuffer(Frames);
	}
}

#else

class CSaguasAppAudio::CImpl
{
};

CSaguasAppAudio::CSaguasAppAudio() = default;
CSaguasAppAudio::~CSaguasAppAudio() = default;
unsigned long CSaguasAppAudio::FindProcess(const char *pAppId)
{
	return 0;
}
bool CSaguasAppAudio::Open(unsigned long ProcessId)
{
	return false;
}
void CSaguasAppAudio::Close()
{
}
bool CSaguasAppAudio::Read(std::vector<int16_t> &vSamples, int TimeoutMs)
{
	return false;
}

#endif
