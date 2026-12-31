#include "saguas_media.h"

#include "menus_style.h"

#include <base/detect.h>
#include <base/math.h>
#include <base/str.h>

#include <engine/font_icons.h>
#include <engine/graphics.h>
#include <engine/image.h>
#include <engine/kernel.h>
#include <engine/shared/config.h>
#include <engine/storage.h>
#include <engine/textrender.h>

#include <game/client/components/chat.h>
#include <game/client/components/console.h>
#include <game/client/components/menus.h>
#include <game/client/components/scoreboard.h>
#include <game/client/gameclient.h>
#include <game/client/ui.h>
#include <game/localization.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <cwchar>
#include <deque>
#include <mutex>
#include <thread>

#if defined(CONF_FAMILY_WINDOWS)
#include "saguas_media_winrt.h"
#endif

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wduplicated-branches"
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#define STBI_NO_STDIO
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STB_IMAGE_IMPLEMENTATION
#include <engine/external/stb/stb_image.h>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace
{
	int64_t NowMs()
	{
		return std::chrono::duration_cast<std::chrono::milliseconds>(
			       std::chrono::steady_clock::now().time_since_epoch())
			.count();
	}

	int64_t NowNs()
	{
		return std::chrono::duration_cast<std::chrono::nanoseconds>(
			       std::chrono::steady_clock::now().time_since_epoch())
			.count();
	}

	ColorRGBA WithAlpha(const ColorRGBA &Color, float Alpha)
	{
		return ColorRGBA(Color.r, Color.g, Color.b, Color.a * Alpha);
	}

	void FormatTime(char *pBuf, size_t BufSize, double Seconds)
	{
		const int Total = Seconds > 0.0 ? (int)Seconds : 0;
		const int Hours = Total / 3600;
		const int Minutes = (Total % 3600) / 60;
		const int Secs = Total % 60;
		if(Hours > 0)
			str_format(pBuf, BufSize, "%d:%02d:%02d", Hours, Minutes, Secs);
		else
			str_format(pBuf, BufSize, "%d:%02d", Minutes, Secs);
	}

	const char *Ellipsize(ITextRender *pTextRender, float Size, const char *pText, float MaxWidth, char *pBuf, size_t BufSize)
	{
		str_copy(pBuf, pText, (int)BufSize);
		if(MaxWidth <= 0.0f || pTextRender->TextWidth(Size, pBuf) <= MaxWidth)
			return pBuf;

		const char *pDots = "...";
		const float DotsWidth = pTextRender->TextWidth(Size, pDots);
		int Length = str_length(pBuf);
		while(Length > 0)
		{
			Length = str_utf8_rewind(pBuf, Length);
			pBuf[Length] = '\0';
			if(pTextRender->TextWidth(Size, pBuf) + DotsWidth <= MaxWidth)
				break;
		}
		str_append(pBuf, pDots, (int)BufSize);
		return pBuf;
	}

	void DrawIcon(ITextRender *pTextRender, const CUIRect &Rect, const char *pIcon, float Size, const ColorRGBA &Color)
	{
		pTextRender->SetFontPreset(EFontPreset::ICON_FONT);
		pTextRender->TextColor(Color);
		pTextRender->TextOutlineColor(ColorRGBA(0.0f, 0.0f, 0.0f, Color.a * 0.35f));
		const float Width = pTextRender->TextWidth(Size, pIcon);
		pTextRender->Text(Rect.x + (Rect.w - Width) * 0.5f, Rect.y + (Rect.h - Size) * 0.5f, Size, pIcon);
		pTextRender->SetFontPreset(EFontPreset::DEFAULT_FONT);
	}
} // namespace

#if defined(CONF_FAMILY_WINDOWS)
namespace
{
	using namespace SaguasWinRT;

	template<typename TOp, typename TResult>
	bool WaitAsyncImpl(TOp *pOp, TResult *pResult, DWORD TimeoutMs)
	{
		if(pOp == nullptr)
			return false;
		IAsyncInfo *pInfo = nullptr;
		if(FAILED(pOp->QueryInterface(IID_SgAsyncInfo, (void **)&pInfo)) || pInfo == nullptr)
			return false;

		// AsyncStatus: Started = 0, Completed = 1, Canceled = 2, Error = 3.
		INT32 Status = 0;
		bool TimedOut = false;
		const ULONGLONG Start = GetTickCount64();
		for(;;)
		{
			if(FAILED(pInfo->get_Status(&Status)) || Status != 0)
				break;
			if(GetTickCount64() - Start >= TimeoutMs)
			{
				pInfo->Cancel();
				TimedOut = true;
				break;
			}
			Sleep(1);
		}

		const bool Success = !TimedOut && Status == 1 && SUCCEEDED(pOp->GetResults(pResult));
		pInfo->Release();
		return Success;
	}

	template<typename T>
	bool WaitAsync(IAsyncOperation<T> *pOp, T *pResult, DWORD TimeoutMs)
	{
		return WaitAsyncImpl(pOp, pResult, TimeoutMs);
	}

	template<typename TResult, typename TProgress>
	bool WaitAsync(IAsyncOperationWithProgress<TResult, TProgress> *pOp, TResult *pResult, DWORD TimeoutMs)
	{
		return WaitAsyncImpl(pOp, pResult, TimeoutMs);
	}

	template<typename T>
	void SafeRelease(T *&pObject)
	{
		if(pObject != nullptr)
		{
			pObject->Release();
			pObject = nullptr;
		}
	}

	HSTRING MakeHString(const wchar_t *pString)
	{
		HSTRING Result = nullptr;
		if(FAILED(WindowsCreateString(pString, (UINT32)wcslen(pString), &Result)))
			return nullptr;
		return Result;
	}

	void ReadHString(HSTRING String, char *pBuffer, size_t BufferSize)
	{
		pBuffer[0] = '\0';
		if(String == nullptr)
			return;
		UINT32 Length = 0;
		const wchar_t *pRaw = WindowsGetStringRawBuffer(String, &Length);
		if(pRaw == nullptr || Length == 0)
			return;
		const int Written = WideCharToMultiByte(CP_UTF8, 0, pRaw, (int)Length, pBuffer, (int)BufferSize - 1, nullptr, nullptr);
		pBuffer[Written < 0 ? 0 : Written] = '\0';
		for(char *p = pBuffer; *p != '\0'; ++p)
		{
			if(*p == '\r' || *p == '\n' || *p == '\t')
				*p = ' ';
		}

		// Strip emoji and variation selectors: the client font has no glyphs
		// for them and renders empty boxes in track titles.
		const char *pRead = pBuffer;
		char *pWrite = pBuffer;
		while(*pRead != '\0')
		{
			const char *pPrev = pRead;
			const int Codepoint = str_utf8_decode(&pRead);
			const int CharBytes = (int)(pRead - pPrev);
			if(CharBytes <= 0)
			{
				pRead = pPrev + 1;
				continue;
			}
			const bool Emoji =
				(Codepoint >= 0x1F000 && Codepoint <= 0x1FAFF) ||
				(Codepoint >= 0xFE00 && Codepoint <= 0xFE0F) ||
				(Codepoint >= 0xE0020 && Codepoint <= 0xE007F) ||
				Codepoint == 0x200D;
			if(Emoji)
				continue;
			memmove(pWrite, pPrev, (size_t)CharBytes);
			pWrite += CharBytes;
		}
		*pWrite = '\0';
	}
} // namespace
#endif

class CSaguasMedia::CProvider
{
public:
	enum class ECommand
	{
		Toggle,
		Next,
		Previous,
		Seek,
	};

	explicit CProvider(CSaguasMedia *pOwner) :
		m_pOwner(pOwner) {}
	~CProvider();

	void Start();
	void Stop();
	void Command(ECommand Type, double Value);

private:
	CSaguasMedia *m_pOwner;

#if defined(CONF_FAMILY_WINDOWS)
	struct SCommand
	{
		ECommand m_Type;
		double m_Value;
	};

	void Run();
	void RunMedia();
	bool EnsureManager();
	bool EnsureBufferFactory();
	void Poll();
	void RequestMediaFetch(IGlobalSystemMediaTransportControlsSession *pSession);
	void FetchMedia(IGlobalSystemMediaTransportControlsSession *pSession);
	void FetchThumbnail(IGlobalSystemMediaTransportControlsSessionMediaProperties *pProperties);
	void Execute(ECommand Type, double Value);
	void Publish(bool Active, bool Playing, bool CanToggle, bool CanNext, bool CanPrev, bool CanSeek, double Position, double Duration);
	void PublishUnavailable();
	void ReleaseSession();
	void ReleaseAll();

	std::thread m_Thread;
	std::atomic<bool> m_Shutdown{false};
	std::mutex m_CmdMutex;
	std::condition_variable m_CmdCv;
	std::deque<SCommand> m_vCommands;

	// Metadata and cover art are fetched on their own thread: a slow media
	// app must not delay the playback controls or the timeline updates.
	std::thread m_MediaThread;
	std::atomic<bool> m_MediaShutdown{false};
	std::mutex m_MediaMutex;
	std::condition_variable m_MediaCv;
	bool m_MediaRequested = false;
	IGlobalSystemMediaTransportControlsSession *m_pMediaSession = nullptr;
	std::atomic<bool> m_MediaReset{false};
	std::mutex m_MediaStateMutex;

	bool m_RoInitialized = false;
	bool m_Available = false;
	IGlobalSystemMediaTransportControlsSessionManager *m_pManager = nullptr;
	IGlobalSystemMediaTransportControlsSession *m_pSession = nullptr;
	IBufferFactory *m_pBufferFactory = nullptr; // created and released on the media thread

	ULONGLONG m_NextManagerAttemptMs = 0;
	ULONGLONG m_NextMediaFetchMs = 0;

	bool m_LastCanToggle = false;
	bool m_LastCanNext = false;
	bool m_LastCanPrev = false;
	bool m_LastCanSeek = false;
	double m_LastPosition = 0.0;
	double m_LastDuration = 0.0;

	char m_aTitle[192] = "";
	char m_aArtist[192] = "";
	char m_aAlbum[192] = "";
	char m_aAppId[256] = "";
	char m_aTrackKey[600] = "";
	bool m_HaveCover = false;
	int m_ThumbnailTries = 0;

	std::vector<uint8_t> m_PendingCover;
	int m_PendingCoverWidth = 0;
	int m_PendingCoverHeight = 0;
	bool m_PendingCoverValid = false;
	bool m_PendingCoverClear = false;
#endif
};

CSaguasMedia::CProvider::~CProvider()
{
	Stop();
}

#if defined(CONF_FAMILY_WINDOWS)

void CSaguasMedia::CProvider::Start()
{
	if(m_Thread.joinable())
		return;
	m_Shutdown = false;
	m_MediaShutdown = false;
	m_Thread = std::thread(&CProvider::Run, this);
	m_MediaThread = std::thread(&CProvider::RunMedia, this);
}

void CSaguasMedia::CProvider::Stop()
{
	if(!m_Thread.joinable() && !m_MediaThread.joinable())
		return;
	m_Shutdown = true;
	m_MediaShutdown = true;
	m_CmdCv.notify_all();
	m_MediaCv.notify_all();
	if(m_Thread.joinable())
		m_Thread.join();
	if(m_MediaThread.joinable())
		m_MediaThread.join();
}

void CSaguasMedia::CProvider::Command(ECommand Type, double Value)
{
	{
		std::lock_guard<std::mutex> Lock(m_CmdMutex);
		m_vCommands.push_back({Type, Value});
	}
	m_CmdCv.notify_one();
}

void CSaguasMedia::CProvider::Run()
{
	const HRESULT InitResult = RoInitialize(RO_INIT_MULTITHREADED);
	if(FAILED(InitResult) && InitResult != RPC_E_CHANGED_MODE)
	{
		PublishUnavailable();
		return;
	}
	m_RoInitialized = SUCCEEDED(InitResult);

	while(!m_Shutdown)
	{
		if(m_pManager == nullptr)
		{
			if(!EnsureManager())
			{
				PublishUnavailable();
				std::unique_lock<std::mutex> Lock(m_CmdMutex);
				m_CmdCv.wait_for(Lock, std::chrono::milliseconds(1000), [this] { return m_Shutdown.load(); });
				continue;
			}
		}

		std::deque<SCommand> Commands;
		{
			std::lock_guard<std::mutex> Lock(m_CmdMutex);
			Commands.swap(m_vCommands);
		}
		for(const SCommand &Cmd : Commands)
			Execute(Cmd.m_Type, Cmd.m_Value);

		Poll();

		std::unique_lock<std::mutex> Lock(m_CmdMutex);
		m_CmdCv.wait_for(Lock, std::chrono::milliseconds(200), [this] { return m_Shutdown.load() || !m_vCommands.empty(); });
	}

	ReleaseAll();
	if(m_RoInitialized)
		RoUninitialize();
}

void CSaguasMedia::CProvider::RunMedia()
{
	const HRESULT InitResult = RoInitialize(RO_INIT_MULTITHREADED);
	if(FAILED(InitResult) && InitResult != RPC_E_CHANGED_MODE)
		return;
	const bool RoInitialized = SUCCEEDED(InitResult);

	for(;;)
	{
		IGlobalSystemMediaTransportControlsSession *pSession = nullptr;
		{
			std::unique_lock<std::mutex> Lock(m_MediaMutex);
			m_MediaCv.wait(Lock, [this] { return m_MediaShutdown.load() || m_MediaRequested; });
			if(m_MediaShutdown)
				break;
			m_MediaRequested = false;
			pSession = m_pMediaSession;
			m_pMediaSession = nullptr;
		}

		if(pSession != nullptr)
		{
			FetchMedia(pSession);
			pSession->Release();
		}
	}

	{
		std::lock_guard<std::mutex> Lock(m_MediaMutex);
		if(m_pMediaSession != nullptr)
		{
			m_pMediaSession->Release();
			m_pMediaSession = nullptr;
		}
	}

	if(m_pBufferFactory != nullptr)
	{
		m_pBufferFactory->Release();
		m_pBufferFactory = nullptr;
	}
	if(RoInitialized)
		RoUninitialize();
}

void CSaguasMedia::CProvider::RequestMediaFetch(IGlobalSystemMediaTransportControlsSession *pSession)
{
	std::lock_guard<std::mutex> Lock(m_MediaMutex);
	if(m_pMediaSession != nullptr)
		m_pMediaSession->Release();
	m_pMediaSession = pSession;
	if(m_pMediaSession != nullptr)
		m_pMediaSession->AddRef();
	m_MediaRequested = true;
	m_MediaCv.notify_one();
}

bool CSaguasMedia::CProvider::EnsureManager()
{
	if(m_pManager != nullptr)
		return true;

	const ULONGLONG Now = GetTickCount64();
	if(Now < m_NextManagerAttemptMs)
		return false;
	m_NextManagerAttemptMs = Now + 2000;

	HSTRING ClassId = MakeHString(L"Windows.Media.Control.GlobalSystemMediaTransportControlsSessionManager");
	if(ClassId == nullptr)
		return false;

	IGlobalSystemMediaTransportControlsSessionManagerStatics *pStatics = nullptr;
	const HRESULT FactoryResult = RoGetActivationFactory(ClassId, IID_IGlobalSystemMediaTransportControlsSessionManagerStatics, (void **)&pStatics);
	WindowsDeleteString(ClassId);
	if(FAILED(FactoryResult) || pStatics == nullptr)
		return false;

	IAsyncOperation<IInspectable *> *pRequest = nullptr;
	const HRESULT RequestResult = pStatics->RequestAsync(&pRequest);
	pStatics->Release();
	if(FAILED(RequestResult) || pRequest == nullptr)
		return false;

	IInspectable *pManagerRaw = nullptr;
	const bool Requested = WaitAsync(pRequest, &pManagerRaw, 5000);
	pRequest->Release();
	if(!Requested || pManagerRaw == nullptr)
		return false;

	IGlobalSystemMediaTransportControlsSessionManager *pManager = nullptr;
	const HRESULT InterfaceResult = pManagerRaw->QueryInterface(IID_IGlobalSystemMediaTransportControlsSessionManager, (void **)&pManager);
	pManagerRaw->Release();
	if(FAILED(InterfaceResult) || pManager == nullptr)
		return false;

	m_pManager = pManager;
	m_Available = true;
	return true;
}

bool CSaguasMedia::CProvider::EnsureBufferFactory()
{
	if(m_pBufferFactory != nullptr)
		return true;

	HSTRING ClassId = MakeHString(L"Windows.Storage.Streams.Buffer");
	if(ClassId == nullptr)
		return false;

	IBufferFactory *pFactory = nullptr;
	const HRESULT Result = RoGetActivationFactory(ClassId, IID_IBufferFactory, (void **)&pFactory);
	WindowsDeleteString(ClassId);
	if(FAILED(Result) || pFactory == nullptr)
		return false;

	m_pBufferFactory = pFactory;
	return true;
}

void CSaguasMedia::CProvider::Poll()
{
	if(m_pManager == nullptr)
		return;

	IGlobalSystemMediaTransportControlsSession *pSession = nullptr;
	const HRESULT SessionResult = m_pManager->GetCurrentSession(&pSession);
	if(FAILED(SessionResult))
	{
		ReleaseSession();
		SafeRelease(m_pManager);
		m_Available = false;
		m_NextManagerAttemptMs = 0;
		PublishUnavailable();
		return;
	}

	if(pSession == nullptr)
	{
		ReleaseSession();
		m_LastPosition = 0.0;
		m_LastDuration = 0.0;
		m_LastCanToggle = false;
		m_LastCanNext = false;
		m_LastCanPrev = false;
		m_LastCanSeek = false;
		m_aAppId[0] = '\0';
		{
			std::lock_guard<std::mutex> Lock(m_MediaStateMutex);
			m_PendingCoverClear = true;
		}
		Publish(false, false, false, false, false, false, 0.0, 0.0);
		return;
	}

	if(pSession != m_pSession)
	{
		SafeRelease(m_pSession);
		m_pSession = pSession;
		m_aAppId[0] = '\0';
		HSTRING AppId = nullptr;
		if(SUCCEEDED(m_pSession->get_SourceAppUserModelId(&AppId)))
		{
			ReadHString(AppId, m_aAppId, sizeof(m_aAppId));
			WindowsDeleteString(AppId);
		}
		{
			std::lock_guard<std::mutex> Lock(m_MediaStateMutex);
			m_aTitle[0] = '\0';
			m_aArtist[0] = '\0';
			m_aAlbum[0] = '\0';
			m_PendingCover.clear();
			m_PendingCoverValid = false;
			m_PendingCoverClear = true;
		}
		m_MediaReset = true;
		m_NextMediaFetchMs = 0;
	}
	else
	{
		pSession->Release();
	}

	bool Playing = false;
	bool CanToggle = true;
	bool CanNext = false;
	bool CanPrev = false;
	bool CanSeek = false;

	IGlobalSystemMediaTransportControlsSessionPlaybackInfo *pPlayback = nullptr;
	if(SUCCEEDED(m_pSession->GetPlaybackInfo(&pPlayback)) && pPlayback != nullptr)
	{
		INT32 Status = 0;
		if(SUCCEEDED(pPlayback->get_PlaybackStatus(&Status)))
			Playing = Status == 4;

		IGlobalSystemMediaTransportControlsSessionPlaybackControls *pControls = nullptr;
		if(SUCCEEDED(pPlayback->get_Controls(&pControls)) && pControls != nullptr)
		{
			BYTE Value = 0;
			if(SUCCEEDED(pControls->get_IsPlayPauseToggleEnabled(&Value)))
				CanToggle = Value != 0;
			if(SUCCEEDED(pControls->get_IsNextEnabled(&Value)))
				CanNext = Value != 0;
			if(SUCCEEDED(pControls->get_IsPreviousEnabled(&Value)))
				CanPrev = Value != 0;
			if(SUCCEEDED(pControls->get_IsPlaybackPositionEnabled(&Value)))
				CanSeek = Value != 0;
			pControls->Release();
		}
		pPlayback->Release();
	}

	double Position = 0.0;
	double Duration = 0.0;
	IGlobalSystemMediaTransportControlsSessionTimelineProperties *pTimeline = nullptr;
	if(SUCCEEDED(m_pSession->GetTimelineProperties(&pTimeline)) && pTimeline != nullptr)
	{
		INT64 Start = 0;
		INT64 End = 0;
		INT64 Current = 0;
		pTimeline->get_StartTime(&Start);
		pTimeline->get_EndTime(&End);
		pTimeline->get_Position(&Current);
		if(End > Start)
		{
			const double ReportedDuration = (double)(End - Start) / 10000000.0;
			// Live streams report sentinel end times (often 2^30 seconds). Do
			// not show a progress bar or a nonsensical duration for those.
			if(ReportedDuration > 0.0 && ReportedDuration < 6.0 * 3600.0)
				Duration = ReportedDuration;
		}
		Position = (double)(Current - Start) / 10000000.0;
		if(Position < 0.0)
			Position = 0.0;
		if(Duration > 0.0)
			Position = std::clamp(Position, 0.0, Duration);
		pTimeline->Release();
	}

	m_LastCanToggle = CanToggle;
	m_LastCanNext = CanNext;
	m_LastCanPrev = CanPrev;
	m_LastCanSeek = CanSeek;
	m_LastPosition = Position;
	m_LastDuration = Duration;

	if(GetTickCount64() >= m_NextMediaFetchMs)
	{
		RequestMediaFetch(m_pSession);
		m_NextMediaFetchMs = GetTickCount64() + 1500;
	}

	Publish(true, Playing, CanToggle, CanNext, CanPrev, CanSeek, Position, Duration);
}

void CSaguasMedia::CProvider::FetchMedia(IGlobalSystemMediaTransportControlsSession *pSession)
{
	if(pSession == nullptr)
		return;

	if(m_MediaReset.exchange(false))
	{
		m_HaveCover = false;
		m_ThumbnailTries = 0;
		m_aTrackKey[0] = '\0';
	}

	IAsyncOperation<IInspectable *> *pOperation = nullptr;
	if(FAILED(pSession->TryGetMediaPropertiesAsync(&pOperation)) || pOperation == nullptr)
		return;

	IInspectable *pPropertiesRaw = nullptr;
	const bool Requested = WaitAsync(pOperation, &pPropertiesRaw, 3000);
	pOperation->Release();
	if(!Requested || pPropertiesRaw == nullptr)
		return;

	IGlobalSystemMediaTransportControlsSessionMediaProperties *pProperties = nullptr;
	const HRESULT InterfaceResult = pPropertiesRaw->QueryInterface(IID_IGlobalSystemMediaTransportControlsSessionMediaProperties, (void **)&pProperties);
	pPropertiesRaw->Release();
	if(FAILED(InterfaceResult) || pProperties == nullptr)
		return;

	char aTitle[192] = "";
	char aArtist[192] = "";
	char aAlbum[192] = "";
	HSTRING Value = nullptr;

	if(SUCCEEDED(pProperties->get_Title(&Value)))
	{
		ReadHString(Value, aTitle, sizeof(aTitle));
		if(Value != nullptr)
			WindowsDeleteString(Value);
		Value = nullptr;
	}
	if(SUCCEEDED(pProperties->get_Artist(&Value)))
	{
		ReadHString(Value, aArtist, sizeof(aArtist));
		if(Value != nullptr)
			WindowsDeleteString(Value);
		Value = nullptr;
	}
	if(aArtist[0] == '\0' && SUCCEEDED(pProperties->get_AlbumArtist(&Value)))
	{
		ReadHString(Value, aArtist, sizeof(aArtist));
		if(Value != nullptr)
			WindowsDeleteString(Value);
		Value = nullptr;
	}
	if(SUCCEEDED(pProperties->get_AlbumTitle(&Value)))
	{
		ReadHString(Value, aAlbum, sizeof(aAlbum));
		if(Value != nullptr)
			WindowsDeleteString(Value);
		Value = nullptr;
	}

	char aTrackKey[600];
	str_format(aTrackKey, sizeof(aTrackKey), "%s\x1f%s\x1f%s", aTitle, aArtist, aAlbum);
	bool Changed;
	{
		std::lock_guard<std::mutex> Lock(m_MediaStateMutex);
		Changed = str_comp(aTrackKey, m_aTrackKey) != 0;
		str_copy(m_aTitle, aTitle);
		str_copy(m_aArtist, aArtist);
		str_copy(m_aAlbum, aAlbum);
		if(Changed)
		{
			str_copy(m_aTrackKey, aTrackKey);
			m_PendingCover.clear();
			m_PendingCoverValid = false;
			m_PendingCoverClear = true;
		}
	}

	if(Changed)
	{
		m_HaveCover = false;
		m_ThumbnailTries = 0;
	}

	if(Changed || (!m_HaveCover && m_ThumbnailTries < 3))
		FetchThumbnail(pProperties);

	pProperties->Release();
}

void CSaguasMedia::CProvider::FetchThumbnail(IGlobalSystemMediaTransportControlsSessionMediaProperties *pProperties)
{
	IRandomAccessStreamReference *pReference = nullptr;
	if(FAILED(pProperties->get_Thumbnail(&pReference)) || pReference == nullptr)
	{
		m_ThumbnailTries++;
		return;
	}

	IAsyncOperation<IInspectable *> *pOpenOperation = nullptr;
	if(FAILED(pReference->OpenReadAsync(&pOpenOperation)) || pOpenOperation == nullptr)
	{
		pReference->Release();
		m_ThumbnailTries++;
		return;
	}
	pReference->Release();

	IInspectable *pStreamRaw = nullptr;
	const bool Opened = WaitAsync(pOpenOperation, &pStreamRaw, 3000);
	pOpenOperation->Release();
	if(!Opened || pStreamRaw == nullptr)
	{
		m_ThumbnailTries++;
		return;
	}

	IRandomAccessStream *pStream = nullptr;
	const HRESULT StreamResult = pStreamRaw->QueryInterface(IID_IRandomAccessStream, (void **)&pStream);
	pStreamRaw->Release();
	if(FAILED(StreamResult) || pStream == nullptr)
	{
		m_ThumbnailTries++;
		return;
	}

	IInputStream *pInput = nullptr;
	const HRESULT InputResult = pStream->GetInputStreamAt(0, &pInput);
	pStream->Release();
	if(FAILED(InputResult) || pInput == nullptr)
	{
		m_ThumbnailTries++;
		return;
	}

	if(!EnsureBufferFactory())
	{
		pInput->Release();
		m_ThumbnailTries++;
		return;
	}

	std::vector<uint8_t> Data;
	const UINT32 ChunkSize = 64 * 1024;
	bool ReadOk = true;
	while(Data.size() < 8 * 1024 * 1024)
	{
		IBuffer *pBuffer = nullptr;
		if(FAILED(m_pBufferFactory->Create(ChunkSize, &pBuffer)) || pBuffer == nullptr)
		{
			ReadOk = false;
			break;
		}

		IAsyncOperationWithProgress<IBuffer *, UINT32> *pRead = nullptr;
		if(FAILED(pInput->ReadAsync(pBuffer, ChunkSize, INPUT_STREAM_OPTIONS_NONE, &pRead)) || pRead == nullptr)
		{
			pBuffer->Release();
			ReadOk = false;
			break;
		}

		IBuffer *pResult = nullptr;
		const bool Read = WaitAsync(pRead, &pResult, 3000);
		pRead->Release();
		if(!Read || pResult == nullptr)
		{
			pBuffer->Release();
			ReadOk = false;
			break;
		}

		UINT32 Length = 0;
		pResult->get_Length(&Length);
		if(Length > 0)
		{
			IBufferByteAccess *pAccess = nullptr;
			if(SUCCEEDED(pResult->QueryInterface(IID_IBufferByteAccess, (void **)&pAccess)) && pAccess != nullptr)
			{
				BYTE *pBytes = nullptr;
				if(SUCCEEDED(pAccess->Buffer(&pBytes)) && pBytes != nullptr)
					Data.insert(Data.end(), pBytes, pBytes + Length);
				pAccess->Release();
			}
		}

		pResult->Release();
		pBuffer->Release();

		if(Length == 0)
			break;
	}
	pInput->Release();

	if(!ReadOk || Data.empty())
	{
		m_ThumbnailTries++;
		return;
	}

	int Width = 0;
	int Height = 0;
	int Components = 0;
	stbi_uc *pPixels = stbi_load_from_memory(Data.data(), (int)Data.size(), &Width, &Height, &Components, 4);
	if(pPixels == nullptr)
	{
		m_ThumbnailTries++;
		return;
	}

	if(Width <= 0 || Height <= 0 || Width > 4096 || Height > 4096 ||
		(size_t)Width * (size_t)Height > 4096u * 4096u)
	{
		stbi_image_free(pPixels);
		m_ThumbnailTries++;
		return;
	}

	{
		std::lock_guard<std::mutex> Lock(m_MediaStateMutex);
		m_PendingCover.assign(pPixels, pPixels + (size_t)Width * (size_t)Height * 4);
		m_PendingCoverWidth = Width;
		m_PendingCoverHeight = Height;
		m_PendingCoverValid = true;
		m_PendingCoverClear = false;
	}
	m_HaveCover = true;
	m_ThumbnailTries = 0;
	stbi_image_free(pPixels);
}

void CSaguasMedia::CProvider::Execute(ECommand Type, double Value)
{
	if(m_pSession == nullptr)
		return;

	switch(Type)
	{
	case ECommand::Toggle:
		if(m_LastCanToggle)
		{
			IAsyncOperation<BYTE> *pOperation = nullptr;
			if(SUCCEEDED(m_pSession->TryTogglePlayPauseAsync(&pOperation)) && pOperation != nullptr)
			{
				BYTE Result = 0;
				WaitAsync(pOperation, &Result, 1500);
				pOperation->Release();
			}
		}
		break;
	case ECommand::Next:
		if(m_LastCanNext)
		{
			IAsyncOperation<BYTE> *pOperation = nullptr;
			if(SUCCEEDED(m_pSession->TrySkipNextAsync(&pOperation)) && pOperation != nullptr)
			{
				BYTE Result = 0;
				WaitAsync(pOperation, &Result, 1500);
				pOperation->Release();
			}
		}
		break;
	case ECommand::Previous:
	{
		double Position = m_LastPosition;
		IGlobalSystemMediaTransportControlsSessionTimelineProperties *pTimeline = nullptr;
		if(SUCCEEDED(m_pSession->GetTimelineProperties(&pTimeline)) && pTimeline != nullptr)
		{
			INT64 Start = 0;
			INT64 Current = 0;
			pTimeline->get_StartTime(&Start);
			pTimeline->get_Position(&Current);
			Position = (double)(Current - Start) / 10000000.0;
			if(Position < 0.0)
				Position = 0.0;
			pTimeline->Release();
		}

		if(Position > 3.0 && m_LastCanSeek)
		{
			IAsyncOperation<BYTE> *pOperation = nullptr;
			if(SUCCEEDED(m_pSession->TryChangePlaybackPositionAsync(0, &pOperation)) && pOperation != nullptr)
			{
				BYTE Result = 0;
				WaitAsync(pOperation, &Result, 1500);
				pOperation->Release();
			}
		}
		else if(m_LastCanPrev)
		{
			IAsyncOperation<BYTE> *pOperation = nullptr;
			if(SUCCEEDED(m_pSession->TrySkipPreviousAsync(&pOperation)) && pOperation != nullptr)
			{
				BYTE Result = 0;
				WaitAsync(pOperation, &Result, 1500);
				pOperation->Release();
			}
		}
		break;
	}
	case ECommand::Seek:
		if(m_LastCanSeek && m_LastDuration > 0.0)
		{
			const double Target = std::clamp(Value, 0.0, m_LastDuration);
			const INT64 Ticks = (INT64)(Target * 10000000.0);
			IAsyncOperation<BYTE> *pOperation = nullptr;
			if(SUCCEEDED(m_pSession->TryChangePlaybackPositionAsync(Ticks, &pOperation)) && pOperation != nullptr)
			{
				BYTE Result = 0;
				WaitAsync(pOperation, &Result, 1500);
				pOperation->Release();
			}
		}
		break;
	}
}

void CSaguasMedia::CProvider::Publish(bool Active, bool Playing, bool CanToggle, bool CanNext, bool CanPrev, bool CanSeek, double Position, double Duration)
{
	char aTitle[192];
	char aArtist[192];
	std::vector<uint8_t> Cover;
	int CoverWidth = 0;
	int CoverHeight = 0;
	bool NewCover = false;
	bool ClearCover = false;
	{
		std::lock_guard<std::mutex> Lock(m_MediaStateMutex);
		str_copy(aTitle, m_aTitle);
		str_copy(aArtist, m_aArtist);
		if(m_PendingCoverValid)
		{
			Cover = std::move(m_PendingCover);
			CoverWidth = m_PendingCoverWidth;
			CoverHeight = m_PendingCoverHeight;
			m_PendingCoverValid = false;
			m_PendingCoverClear = false;
			NewCover = true;
		}
		else if(m_PendingCoverClear)
		{
			m_PendingCoverClear = false;
			ClearCover = true;
		}
	}

	std::lock_guard<std::mutex> Lock(m_pOwner->m_StateMutex);
	SMediaState &State = m_pOwner->m_State;

	State.m_Available = m_Available;
	State.m_Active = Active;
	State.m_Playing = Playing;
	State.m_CanToggle = CanToggle;
	State.m_CanNext = CanNext;
	State.m_CanPrev = CanPrev;
	State.m_CanSeek = CanSeek;
	State.m_Duration = Duration;
	State.m_Position = Position;
	State.m_TimestampMs = NowMs();
	str_copy(State.m_aTitle, aTitle);
	str_copy(State.m_aArtist, aArtist);
	str_copy(State.m_aAppId, m_aAppId);

	if(NewCover)
	{
		State.m_vCover = std::move(Cover);
		State.m_CoverWidth = CoverWidth;
		State.m_CoverHeight = CoverHeight;
		State.m_CoverSerial++;
	}
	else if(ClearCover)
	{
		if(!State.m_vCover.empty())
		{
			State.m_vCover.clear();
			State.m_CoverWidth = 0;
			State.m_CoverHeight = 0;
			State.m_CoverSerial++;
		}
	}
}

void CSaguasMedia::CProvider::PublishUnavailable()
{
	std::lock_guard<std::mutex> Lock(m_pOwner->m_StateMutex);
	SMediaState &State = m_pOwner->m_State;

	State.m_Available = false;
	State.m_Active = false;
	State.m_Playing = false;
	State.m_CanToggle = false;
	State.m_CanNext = false;
	State.m_CanPrev = false;
	State.m_CanSeek = false;
	State.m_Duration = 0.0;
	State.m_Position = 0.0;
	State.m_TimestampMs = NowMs();
	State.m_aTitle[0] = '\0';
	State.m_aArtist[0] = '\0';
	State.m_aAppId[0] = '\0';
	if(!State.m_vCover.empty())
	{
		State.m_vCover.clear();
		State.m_CoverWidth = 0;
		State.m_CoverHeight = 0;
		State.m_CoverSerial++;
	}
}

void CSaguasMedia::CProvider::ReleaseSession()
{
	SafeRelease(m_pSession);
}

void CSaguasMedia::CProvider::ReleaseAll()
{
	ReleaseSession();
	SafeRelease(m_pManager);
	m_Available = false;
}

#else

void CSaguasMedia::CProvider::Start()
{
	std::lock_guard<std::mutex> Lock(m_pOwner->m_StateMutex);
	m_pOwner->m_State.m_Available = false;
}

void CSaguasMedia::CProvider::Stop()
{
}

void CSaguasMedia::CProvider::Command(ECommand Type, double Value)
{
}

#endif

CSaguasMedia::CSaguasMedia() = default;

CSaguasMedia::~CSaguasMedia()
{
	StopProvider();
}

CSaguasMedia::SNowPlaying CSaguasMedia::NowPlaying()
{
	std::lock_guard<std::mutex> Lock(m_StateMutex);
	SNowPlaying Result;
	Result.m_Playing = m_State.m_Active && m_State.m_Playing;
	str_copy(Result.m_aTitle, m_State.m_aTitle);
	str_copy(Result.m_aArtist, m_State.m_aArtist);
	str_copy(Result.m_aAppId, m_State.m_aAppId);
	return Result;
}

void CSaguasMedia::StopProvider()
{
	if(m_pProvider != nullptr)
	{
		m_pProvider->Stop();
		m_pProvider.reset();
	}
}

void CSaguasMedia::OnInit()
{
	m_SymbolTexture = Graphics()->LoadTexture("saguas_badge.png", IStorage::TYPE_ALL);
	m_pProvider = std::make_unique<CProvider>(this);
	m_pProvider->Start();
}

void CSaguasMedia::OnShutdown()
{
	StopProvider();
	RestoreCursor();
	Graphics()->UnloadTexture(&m_SymbolTexture);
	Graphics()->UnloadTexture(&m_CoverTexture);
}

void CSaguasMedia::OnReset()
{
	m_Transition = 0.0f;
	m_TransitionSpeed = 0.0f;
	m_Seeking = false;
	m_SeekPreview = 0.0;
}

void CSaguasMedia::UpdateCursor()
{
#if defined(CONF_FAMILY_WINDOWS)
	// The window gives the mouse back while it is in the background and takes it
	// again by itself, so the mouse mode must not be touched before it is active.
	if(!Kernel()->RequestInterface<IEngineGraphics>()->WindowActive())
		return;

	const bool InGame = Client()->State() == IClient::STATE_ONLINE || Client()->State() == IClient::STATE_DEMOPLAYBACK;
	const bool ChatActive = InGame && g_Config.m_SgMediaPlayer != 0 && !GameClient()->m_SaguasFocus.HideMedia() && GameClient()->m_Chat.IsActive();
	const bool WantCursor = ChatActive &&
				!GameClient()->m_Menus.IsActive() &&
				!GameClient()->m_GameConsole.IsActive() &&
				!GameClient()->m_Scoreboard.IsActive();

	if(WantCursor)
	{
		if(!m_CursorTaken)
		{
			Input()->MouseModeAbsolute();
			m_CursorTaken = true;
		}

		const vec2 WindowSize(
			(float)std::max(1, Graphics()->WindowWidth()),
			(float)std::max(1, Graphics()->WindowHeight()));
		const vec2 Native = Input()->NativeMousePos();
		const vec2 Updated = Ui()->UpdatedMousePos();
		Ui()->OnCursorMove(Native.x - Updated.x, Native.y - Updated.y);
	}
	else if(m_CursorTaken)
	{
		RestoreCursor();
	}
#endif
}

void CSaguasMedia::RestoreCursor()
{
	if(!m_CursorTaken)
		return;

	// Everything but the console uses the relative mode, menus and scoreboard too.
	// The console sets its own mode and goes back to the relative one when it closes.
	if(!GameClient()->m_GameConsole.IsActive())
		Input()->MouseModeRelative();
	m_CursorTaken = false;
}

void CSaguasMedia::OnUpdate()
{
	UpdateCursor();
}

void CSaguasMedia::OnRender()
{
	if(Client()->State() != IClient::STATE_ONLINE && Client()->State() != IClient::STATE_DEMOPLAYBACK)
		return;
	if(g_Config.m_SgMediaPlayer == 0 || GameClient()->m_SaguasFocus.HideMedia())
		return;
	if(GameClient()->m_Menus.IsActive() || GameClient()->m_GameConsole.IsActive() || GameClient()->m_Scoreboard.IsActive())
		return;

	const CScreenRect PreviousScreen = Graphics()->GetScreen();

	const bool ChatActive = GameClient()->m_Chat.IsActive();
	const float Target = ChatActive ? 1.0f : 0.0f;

	const int64_t Now = NowNs();
	if(m_LastFrameNs == 0)
		m_LastFrameNs = Now;
	float Delta = (float)((Now - m_LastFrameNs) / 1000000000.0);
	Delta = std::clamp(Delta, 0.0f, 0.1f);
	m_LastFrameNs = Now;

	// Spring with a small overshoot. Small steps keep it stable at low frame rates.
	constexpr float Stiffness = 300.0f;
	constexpr float Damping = 25.0f;
	constexpr float MaxStep = 1.0f / 240.0f;
	for(float Left = Delta; Left > 0.0f; Left -= MaxStep)
	{
		const float Step = std::min(Left, MaxStep);
		m_TransitionSpeed += ((Target - m_Transition) * Stiffness - m_TransitionSpeed * Damping) * Step;
		m_Transition += m_TransitionSpeed * Step;
	}
	if(absolute(Target - m_Transition) < 0.001f && absolute(m_TransitionSpeed) < 0.01f)
	{
		m_Transition = Target;
		m_TransitionSpeed = 0.0f;
	}

	const float Scale = std::clamp(g_Config.m_SgMediaPlayerScale / 100.0f, 0.5f, 1.5f);

	SMediaState State;
	bool NewCover = false;
	{
		std::lock_guard<std::mutex> Lock(m_StateMutex);
		const SMediaState &Shared = m_State;
		State.m_Available = Shared.m_Available;
		State.m_Active = Shared.m_Active;
		State.m_Playing = Shared.m_Playing;
		State.m_CanToggle = Shared.m_CanToggle;
		State.m_CanNext = Shared.m_CanNext;
		State.m_CanPrev = Shared.m_CanPrev;
		State.m_CanSeek = Shared.m_CanSeek;
		State.m_Duration = Shared.m_Duration;
		State.m_Position = Shared.m_Position;
		State.m_TimestampMs = Shared.m_TimestampMs;
		State.m_CoverSerial = Shared.m_CoverSerial;
		State.m_CoverWidth = Shared.m_CoverWidth;
		State.m_CoverHeight = Shared.m_CoverHeight;
		str_copy(State.m_aTitle, Shared.m_aTitle);
		str_copy(State.m_aArtist, Shared.m_aArtist);
		if(Shared.m_CoverSerial != m_UploadedCoverSerial)
		{
			State.m_vCover = Shared.m_vCover;
			NewCover = true;
		}
	}

	if(NewCover)
		UploadCover(State);

	const bool Listening = !GameClient()->m_SaguasMusic.ListeningTo().empty();
	const float WaveTarget = (State.m_Active && State.m_Playing) || Listening ? 1.0f : 0.0f;
	m_WaveLevel += (WaveTarget - m_WaveLevel) * std::min(1.0f, Delta * 6.0f);
	m_WaveTime += Delta;

	const CUIRect *pScreen = Ui()->Screen();
	Graphics()->MapScreenToSize(pScreen->w, pScreen->h);

	// The symbol leaves first, then the content enters once the island has room for it.
	const CUIRect Island = IslandRect(Scale);
	const float CompactAlpha = std::clamp(1.0f - m_Transition / 0.35f, 0.0f, 1.0f);
	const float ContentAlpha = std::clamp((m_Transition - 0.7f) / 0.3f, 0.0f, 1.0f);
	RenderIsland(Island, Scale);
	if(CompactAlpha > 0.0f)
		RenderCompact(Island, CompactAlpha, Scale);
	if(ContentAlpha > 0.0f)
	{
		Ui()->ClipEnable(&Island);
		RenderExpanded(State, ContentAlpha, Scale, ChatActive);
		Ui()->ClipDisable();
		RenderPeople(Island, ContentAlpha, Scale, ChatActive);
	}
	else
	{
		m_Seeking = false;
		m_VolumeDragging = false;
		m_PeopleScroll = 0;
	}

	Graphics()->MapScreen(PreviousScreen);
}

void CSaguasMedia::UploadCover(const SMediaState &State)
{
	Graphics()->UnloadTexture(&m_CoverTexture);

	if(State.m_CoverWidth > 0 && State.m_CoverHeight > 0 &&
		State.m_vCover.size() == (size_t)State.m_CoverWidth * (size_t)State.m_CoverHeight * 4)
	{
		CImageInfo Info;
		Info.m_Width = State.m_CoverWidth;
		Info.m_Height = State.m_CoverHeight;
		Info.m_Format = CImageInfo::FORMAT_RGBA;
		Info.Allocate();
		if(Info.m_pData != nullptr)
		{
			memcpy(Info.m_pData, State.m_vCover.data(), State.m_vCover.size());
			m_CoverTexture = Graphics()->LoadTextureRawMove(Info, 0, "saguas-media-cover");
		}
	}

	m_UploadedCoverSerial = State.m_CoverSerial;
}

CUIRect CSaguasMedia::IslandRect(float Scale) const
{
	const CUIRect *pScreen = Ui()->Screen();
	const float Size = std::max(0.0f, m_Transition);
	CUIRect Island;
	Island.w = std::min(mix(22.0f * Scale, 380.0f * Scale, Size), pScreen->w - 8.0f);
	Island.h = mix(32.0f * Scale, 68.0f * Scale, Size);
	Island.x = pScreen->x + (pScreen->w - Island.w) * 0.5f;
	Island.y = pScreen->y + 50.0f;
	return Island;
}

void CSaguasMedia::RenderIsland(const CUIRect &Island, float Scale)
{
	// Only the symbol is visible while the chat is closed.
	const float Alpha = std::clamp(m_Transition * 5.0f, 0.0f, 1.0f);
	if(Alpha <= 0.0f)
		return;

	const float Rounding = std::min(std::min(Island.w, Island.h) * 0.5f, 20.0f * Scale);
	CUIRect Inner;
	Island.Margin(1.0f, &Inner);
	Graphics()->TextureClear();
	Island.Draw(WithAlpha(MenuStyle::Border, Alpha), IGraphics::CORNER_ALL, Rounding);
	Inner.Draw(WithAlpha(MenuStyle::Panel, Alpha), IGraphics::CORNER_ALL, Rounding - 1.0f);
}

void CSaguasMedia::RenderCompact(const CUIRect &Island, float Alpha, float Scale)
{
	const float CenterX = Island.x + Island.w * 0.5f;

	// The symbol does not fill its square texture.
	constexpr float U0 = 74.0f / 256.0f, U1 = 194.0f / 256.0f;
	constexpr float V0 = 30.0f / 256.0f, V1 = 212.0f / 256.0f;
	const float Height = 21.0f * Scale;
	const float Width = Height * (U1 - U0) / (V1 - V0);
	if(m_SymbolTexture.IsValid())
	{
		Graphics()->TextureSet(m_SymbolTexture);
		Graphics()->QuadsBegin();
		Graphics()->QuadsSetSubset(U0, V0, U1, V1);
		// A soft shadow keeps the symbol readable on bright maps.
		Graphics()->SetColor(0.0f, 0.0f, 0.0f, Alpha * 0.35f);
		const IGraphics::CQuadItem Shadow(CenterX - Width * 0.5f + 0.8f, Island.y + 0.8f, Width, Height);
		Graphics()->QuadsDrawTL(&Shadow, 1);
		Graphics()->SetColor(1.0f, 1.0f, 1.0f, Alpha * 0.8f);
		const IGraphics::CQuadItem Symbol(CenterX - Width * 0.5f, Island.y, Width, Height);
		Graphics()->QuadsDrawTL(&Symbol, 1);
		Graphics()->QuadsEnd();
		Graphics()->QuadsSetSubset(0.0f, 0.0f, 1.0f, 1.0f);
	}

	const float WaveAlpha = Alpha * m_WaveLevel;
	if(WaveAlpha <= 0.01f)
		return;

	constexpr int NumBars = 5;
	constexpr float aSpeeds[NumBars] = {5.1f, 7.3f, 6.2f, 8.1f, 5.7f};
	const float BarWidth = 1.6f * Scale;
	const float BarGap = 1.6f * Scale;
	const float MaxBarHeight = 7.0f * Scale;
	const float CenterY = Island.y + Height + 2.0f * Scale + MaxBarHeight * 0.5f;
	const float StartX = CenterX - (NumBars * BarWidth + (NumBars - 1) * BarGap) * 0.5f;
	// Green while your music is being shared, so that it is never forgotten.
	const ColorRGBA WaveColor = GameClient()->m_SaguasMusic.IsSharing() ? MenuStyle::Success : MenuStyle::Link;
	Graphics()->TextureClear();
	for(int i = 0; i < NumBars; i++)
	{
		const float Wave = 0.5f + 0.35f * std::sin(m_WaveTime * aSpeeds[i] + i * 1.7f) + 0.15f * std::sin(m_WaveTime * aSpeeds[i] * 1.9f + i);
		const float BarHeight = mix(BarWidth, MaxBarHeight, std::clamp(Wave, 0.0f, 1.0f) * m_WaveLevel);
		const float X = StartX + i * (BarWidth + BarGap);
		Graphics()->DrawRect(X + 0.6f, CenterY - BarHeight * 0.5f + 0.6f, BarWidth, BarHeight, ColorRGBA(0.0f, 0.0f, 0.0f, WaveAlpha * 0.35f), IGraphics::CORNER_ALL, BarWidth * 0.5f);
		Graphics()->DrawRect(X, CenterY - BarHeight * 0.5f, BarWidth, BarHeight, WithAlpha(WaveColor, WaveAlpha * 0.85f), IGraphics::CORNER_ALL, BarWidth * 0.5f);
	}
}

void CSaguasMedia::RenderExpanded(const SMediaState &State, float Alpha, float Scale, bool ChatActive)
{
	const CUIRect *pScreen = Ui()->Screen();

	const ColorRGBA OldTextColor = TextRender()->GetTextColor();
	const ColorRGBA OldTextOutline = TextRender()->GetTextOutlineColor();

	const float PanelWidth = std::min(380.0f * Scale, pScreen->w - 16.0f);
	const float PanelHeight = 68.0f * Scale;
	const float PanelX = pScreen->x + (pScreen->w - PanelWidth) * 0.5f;
	const float PanelY = pScreen->y + 50.0f;

	const float Padding = 9.0f * Scale;
	const float CoverSize = PanelHeight - Padding * 2.0f;
	const float CoverX = PanelX + Padding + 3.0f * Scale;
	const float CoverY = PanelY + Padding;

	Graphics()->TextureClear();
	Graphics()->DrawRect(CoverX - 1.0f, CoverY - 1.0f, CoverSize + 2.0f, CoverSize + 2.0f, WithAlpha(MenuStyle::Border, Alpha * 0.8f), IGraphics::CORNER_ALL, 6.0f * Scale);
	if(!m_CoverTexture.IsValid())
	{
		Graphics()->DrawRect(CoverX, CoverY, CoverSize, CoverSize, WithAlpha(MenuStyle::SurfaceElevated, Alpha), IGraphics::CORNER_ALL, 5.0f * Scale);
		CUIRect IconRect = {CoverX, CoverY, CoverSize, CoverSize};
		DrawIcon(TextRender(), IconRect, FontIcon::MUSIC, CoverSize * 0.38f, WithAlpha(MenuStyle::TextMuted, Alpha * 0.9f));
	}
	else
	{
		// Center-crop the cover into the square slot instead of stretching it.
		float U0 = 0.0f, V0 = 0.0f, U1 = 1.0f, V1 = 1.0f;
		if(State.m_CoverWidth > 0 && State.m_CoverHeight > 0)
		{
			const float SourceAspect = (float)State.m_CoverWidth / (float)State.m_CoverHeight;
			if(SourceAspect > 1.0f)
			{
				const float Visible = 1.0f / SourceAspect;
				U0 = (1.0f - Visible) * 0.5f;
				U1 = 1.0f - U0;
			}
			else if(SourceAspect < 1.0f)
			{
				const float Visible = SourceAspect;
				V0 = (1.0f - Visible) * 0.5f;
				V1 = 1.0f - V0;
			}
		}
		Graphics()->TextureSet(m_CoverTexture);
		Graphics()->QuadsBegin();
		Graphics()->QuadsSetSubset(U0, V0, U1, V1);
		Graphics()->SetColor(1.0f, 1.0f, 1.0f, Alpha);
		IGraphics::CQuadItem Quad(CoverX, CoverY, CoverSize, CoverSize);
		Graphics()->QuadsDrawTL(&Quad, 1);
		Graphics()->QuadsEnd();
		Graphics()->QuadsSetSubset(0.0f, 0.0f, 1.0f, 1.0f);
		Graphics()->TextureClear();
	}

	const float TextX = CoverX + CoverSize + 10.0f * Scale;
	const float ControlsWidth = 92.0f * Scale;
	const float TextRight = PanelX + PanelWidth - 10.0f * Scale - ControlsWidth - 8.0f * Scale;
	const float TextWidthMax = std::max(30.0f, TextRight - TextX);
	const float TitleSize = 13.5f * Scale;
	const float ArtistSize = 10.0f * Scale;
	const float TimeSize = 8.5f * Scale;

	const char *pTitle;
	const char *pArtist;
	if(State.m_Active)
	{
		pTitle = State.m_aTitle[0] != '\0' ? State.m_aTitle : "Música";
		pArtist = State.m_aArtist[0] != '\0' ? State.m_aArtist : "Artista desconhecido";
	}
	else if(State.m_Available)
	{
		pTitle = "Nada tocando";
		pArtist = "Abra seu player de música";
	}
	else
	{
		pTitle = "Player indisponível";
		pArtist = "Integração com o Windows indisponível";
	}

	char aTitle[256];
	char aArtist[256];
	Ellipsize(TextRender(), TitleSize, pTitle, TextWidthMax, aTitle, sizeof(aTitle));
	Ellipsize(TextRender(), ArtistSize, pArtist, TextWidthMax, aArtist, sizeof(aArtist));

	TextRender()->TextColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f * Alpha));
	TextRender()->TextOutlineColor(ColorRGBA(0.0f, 0.0f, 0.0f, 0.35f * Alpha));
	TextRender()->Text(TextX, PanelY + 9.0f * Scale, TitleSize, aTitle);
	TextRender()->TextColor(WithAlpha(MenuStyle::TextSecondary, Alpha));
	TextRender()->TextOutlineColor(ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f * Alpha));
	TextRender()->Text(TextX, PanelY + 25.0f * Scale, ArtistSize, aArtist);

	double Position = State.m_Position;
	if(State.m_Playing && State.m_TimestampMs > 0)
		Position += (double)(NowMs() - State.m_TimestampMs) / 1000.0;
	if(State.m_Duration > 0.0)
		Position = std::clamp(Position, 0.0, State.m_Duration);
	if(m_Seeking)
		Position = m_SeekPreview;

	const bool ShowBar = State.m_Active && State.m_Duration > 0.0;
	const float BarY = PanelY + 50.0f * Scale;
	const float BarHeight = 3.5f * Scale;
	const float TimeWidth = 28.0f * Scale;
	const float BarX = TextX + TimeWidth + 4.0f * Scale;
	const float BarWidth = std::max(8.0f, TextWidthMax - (TimeWidth + 4.0f * Scale) * 2.0f);
	const float Progress = ShowBar ? (float)std::clamp(Position / State.m_Duration, 0.0, 1.0) : 0.0f;

	if(State.m_Active)
	{
		char aPosition[16];
		char aDuration[16];
		FormatTime(aPosition, sizeof(aPosition), Position);
		FormatTime(aDuration, sizeof(aDuration), State.m_Duration);
		TextRender()->TextColor(WithAlpha(MenuStyle::TextMuted, Alpha));
		TextRender()->TextOutlineColor(ColorRGBA(0.0f, 0.0f, 0.0f, 0.2f * Alpha));
		TextRender()->Text(TextX, BarY - 9.0f * Scale, TimeSize, aPosition);

		if(ShowBar)
		{
			const float DurationWidth = TextRender()->TextWidth(TimeSize, aDuration);
			TextRender()->Text(TextX + TextWidthMax - DurationWidth, BarY - 9.0f * Scale, TimeSize, aDuration);

			Graphics()->TextureClear();
			Graphics()->DrawRect(BarX, BarY, BarWidth, BarHeight, ColorRGBA(1.0f, 1.0f, 1.0f, 0.10f * Alpha), IGraphics::CORNER_ALL, BarHeight * 0.5f);
			if(Progress > 0.0f)
				Graphics()->DrawRect(BarX, BarY, BarWidth * Progress, BarHeight, WithAlpha(MenuStyle::AccentBright, Alpha), IGraphics::CORNER_ALL, BarHeight * 0.5f);
		}
		else
		{
			const char *pLive = "AO VIVO";
			const float LiveWidth = TextRender()->TextWidth(TimeSize, pLive);
			TextRender()->TextColor(WithAlpha(MenuStyle::Danger, Alpha));
			TextRender()->Text(TextX + TextWidthMax - LiveWidth, BarY - 9.0f * Scale, TimeSize, pLive);
		}
	}

	const float ControlsX = PanelX + PanelWidth - 10.0f * Scale - ControlsWidth;
	const float CenterY = PanelY + PanelHeight * 0.5f;
	const float PrevSize = 24.0f * Scale;
	const float PlaySize = 32.0f * Scale;
	const float NextSize = 24.0f * Scale;
	const CUIRect PrevRect = {ControlsX, CenterY - PrevSize * 0.5f, PrevSize, PrevSize};
	const CUIRect PlayRect = {ControlsX + 24.0f * Scale + 6.0f * Scale, CenterY - PlaySize * 0.5f, PlaySize, PlaySize};
	const CUIRect NextRect = {PlayRect.x + PlaySize + 6.0f * Scale, CenterY - NextSize * 0.5f, NextSize, NextSize};
	const CUIRect BarRect = {BarX, BarY - 7.0f * Scale, BarWidth, BarHeight + 14.0f * Scale};

	const vec2 Mouse = ChatActive ? MousePos() : vec2(-10000.0f, -10000.0f);

	const bool AllowInput = ChatActive && Alpha > 0.6f;
	const bool PlayEnabled = State.m_Active && State.m_CanToggle;
	const bool PrevEnabled = State.m_Active && State.m_CanPrev;
	const bool NextEnabled = State.m_Active && State.m_CanNext;
	const bool HoverPlay = AllowInput && PlayEnabled && PlayRect.Inside(Mouse);
	const bool HoverPrev = AllowInput && PrevEnabled && PrevRect.Inside(Mouse);
	const bool HoverNext = AllowInput && NextEnabled && NextRect.Inside(Mouse);

	if(AllowInput)
	{
		if(Input()->KeyPress(KEY_MOUSE_1) && !m_Seeking)
		{
			if(PlayRect.Inside(Mouse))
			{
				if(PlayEnabled && m_pProvider != nullptr)
					m_pProvider->Command(CProvider::ECommand::Toggle, 0.0);
			}
			else if(PrevRect.Inside(Mouse))
			{
				if(PrevEnabled && m_pProvider != nullptr)
					m_pProvider->Command(CProvider::ECommand::Previous, 0.0);
			}
			else if(NextRect.Inside(Mouse))
			{
				if(NextEnabled && m_pProvider != nullptr)
					m_pProvider->Command(CProvider::ECommand::Next, 0.0);
			}
			else if(ShowBar && State.m_CanSeek && BarRect.Inside(Mouse))
			{
				m_Seeking = true;
				m_SeekPreview = State.m_Duration * (double)std::clamp((Mouse.x - BarX) / BarWidth, 0.0f, 1.0f);
			}
		}

		if(m_Seeking)
		{
			if(Input()->KeyIsPressed(KEY_MOUSE_1))
			{
				m_SeekPreview = State.m_Duration * (double)std::clamp((Mouse.x - BarX) / BarWidth, 0.0f, 1.0f);
			}
			else
			{
				if(m_pProvider != nullptr && State.m_CanSeek && State.m_Duration > 0.0)
					m_pProvider->Command(CProvider::ECommand::Seek, m_SeekPreview);
				m_Seeking = false;
			}
		}
	}
	else
	{
		m_Seeking = false;
	}

	if(HoverPrev)
		Graphics()->DrawRect(PrevRect.x, PrevRect.y, PrevRect.w, PrevRect.h, WithAlpha(MenuStyle::TabHover, Alpha * 0.8f), IGraphics::CORNER_ALL, 5.0f * Scale);
	if(HoverNext)
		Graphics()->DrawRect(NextRect.x, NextRect.y, NextRect.w, NextRect.h, WithAlpha(MenuStyle::TabHover, Alpha * 0.8f), IGraphics::CORNER_ALL, 5.0f * Scale);

	const ColorRGBA PrevColor = WithAlpha(PrevEnabled ? (HoverPrev ? ColorRGBA(1.0f, 1.0f, 1.0f, 1.0f) : MenuStyle::TextSecondary) : MenuStyle::TextMuted, Alpha * (PrevEnabled ? 1.0f : 0.5f));
	const ColorRGBA NextColor = WithAlpha(NextEnabled ? (HoverNext ? ColorRGBA(1.0f, 1.0f, 1.0f, 1.0f) : MenuStyle::TextSecondary) : MenuStyle::TextMuted, Alpha * (NextEnabled ? 1.0f : 0.5f));

	DrawIcon(TextRender(), PrevRect, FontIcon::BACKWARD_STEP, 11.0f * Scale, PrevColor);
	DrawIcon(TextRender(), NextRect, FontIcon::FORWARD_STEP, 11.0f * Scale, NextColor);

	const ColorRGBA PlayFill = HoverPlay ? WithAlpha(MenuStyle::Link, Alpha) : WithAlpha(MenuStyle::Accent, Alpha * (PlayEnabled ? 0.95f : 0.35f));
	Graphics()->DrawRect(PlayRect.x, PlayRect.y, PlayRect.w, PlayRect.h, PlayFill, IGraphics::CORNER_ALL, PlayRect.w * 0.5f);
	DrawIcon(TextRender(), PlayRect, State.m_Playing ? FontIcon::PAUSE : FontIcon::PLAY, 13.0f * Scale, ColorRGBA(1.0f, 1.0f, 1.0f, Alpha * (PlayEnabled ? 1.0f : 0.45f)));

	if(ShowBar && State.m_CanSeek && (BarRect.Inside(Mouse) || m_Seeking) && AllowInput)
	{
		const float KnobX = BarX + BarWidth * Progress;
		const float KnobRadius = 3.5f * Scale;
		Graphics()->DrawRect(KnobX - KnobRadius, BarY + BarHeight * 0.5f - KnobRadius, KnobRadius * 2.0f, KnobRadius * 2.0f, ColorRGBA(0.85f, 0.90f, 1.0f, Alpha), IGraphics::CORNER_ALL, KnobRadius);
	}

	TextRender()->TextColor(OldTextColor);
	TextRender()->TextOutlineColor(OldTextOutline);
}

vec2 CSaguasMedia::MousePos() const
{
	const CUIRect *pScreen = Ui()->Screen();
	const vec2 WindowSize(
		(float)std::max(1, Graphics()->WindowWidth()),
		(float)std::max(1, Graphics()->WindowHeight()));
	return Ui()->UpdatedMousePos() * vec2(pScreen->w, pScreen->h) / WindowSize;
}

void CSaguasMedia::RenderPeople(const CUIRect &Island, float Alpha, float Scale, bool ChatActive)
{
	CSaguasMusic &Music = GameClient()->m_SaguasMusic;
	const std::vector<CSaguasMusic::SPerson> &vPeople = Music.People();

	const ColorRGBA OldTextColor = TextRender()->GetTextColor();
	const ColorRGBA OldTextOutline = TextRender()->GetTextOutlineColor();

	constexpr int MaxRows = 5;
	const float Padding = 9.0f * Scale;
	const float HeaderHeight = 22.0f * Scale;
	const float RowHeight = 25.0f * Scale;
	const float FooterHeight = 15.0f * Scale;
	const int NumRows = std::clamp((int)vPeople.size(), 1, MaxRows);
	m_PeopleScroll = std::clamp(m_PeopleScroll, 0, std::max(0, (int)vPeople.size() - MaxRows));

	CUIRect Panel = Island;
	Panel.y += Island.h + 6.0f * Scale;
	Panel.h = Padding * 2.0f + HeaderHeight + NumRows * RowHeight + FooterHeight;
	const float Rounding = 14.0f * Scale;
	CUIRect View;
	Panel.Margin(1.0f, &View);
	Graphics()->TextureClear();
	Panel.Draw(WithAlpha(MenuStyle::Border, Alpha), IGraphics::CORNER_ALL, Rounding);
	View.Draw(WithAlpha(MenuStyle::Panel, Alpha), IGraphics::CORNER_ALL, Rounding - 1.0f);
	Panel.Margin(Padding, &View);

	const vec2 Mouse = ChatActive ? MousePos() : vec2(-10000.0f, -10000.0f);
	const bool AllowInput = ChatActive && Alpha > 0.6f;
	const bool Clicked = AllowInput && Input()->KeyPress(KEY_MOUSE_1);
	if(AllowInput && Panel.Inside(Mouse))
	{
		if(Input()->KeyPress(KEY_MOUSE_WHEEL_DOWN))
			m_PeopleScroll++;
		if(Input()->KeyPress(KEY_MOUSE_WHEEL_UP))
			m_PeopleScroll--;
		m_PeopleScroll = std::clamp(m_PeopleScroll, 0, std::max(0, (int)vPeople.size() - MaxRows));
	}

	const auto DrawText = [&](const CUIRect &Rect, const char *pText, float Size, const ColorRGBA &Color, bool Center = false) {
		char aText[512];
		Ellipsize(TextRender(), Size, pText, Rect.w, aText, sizeof(aText));
		TextRender()->TextColor(WithAlpha(Color, Alpha));
		TextRender()->TextOutlineColor(ColorRGBA(0.0f, 0.0f, 0.0f, 0.3f * Alpha));
		const float X = Center ? Rect.x + (Rect.w - TextRender()->TextWidth(Size, aText)) * 0.5f : Rect.x;
		TextRender()->Text(X, Rect.y + (Rect.h - Size) * 0.5f - Size * 0.1f, Size, aText);
	};
	const auto DoButton = [&](const CUIRect &Rect, const char *pText, bool Active) {
		const bool Hover = AllowInput && Rect.Inside(Mouse);
		const ColorRGBA Fill = Active ? MenuStyle::Accent : (Hover ? MenuStyle::TabHover : MenuStyle::SurfaceElevated);
		Graphics()->TextureClear();
		Rect.Draw(WithAlpha(Fill, Alpha * (Active && Hover ? 0.8f : 1.0f)), IGraphics::CORNER_ALL, Rect.h * 0.5f);
		CUIRect Label;
		Rect.VMargin(6.0f * Scale, &Label);
		DrawText(Label, pText, 9.0f * Scale, ColorRGBA(1.0f, 1.0f, 1.0f, 1.0f), true);
		return Hover && Clicked;
	};

	CUIRect Header, Row, Footer, Button;
	View.HSplitTop(HeaderHeight, &Header, &View);
	Header.h -= 4.0f * Scale;
	Header.VSplitRight(140.0f * Scale, &Header, &Button);
	char aBuf[512];
	str_format(aBuf, sizeof(aBuf), "%s (%d)", Localize("Using the client"), (int)vPeople.size());
	DrawText(Header, aBuf, 11.0f * Scale, MenuStyle::Link);
	if(DoButton(Button, Music.IsSharing() ? Localize("Stop sharing") : Localize("Share my music"), Music.IsSharing()))
		Music.SetSharing(!Music.IsSharing());

	if(vPeople.empty())
	{
		View.HSplitTop(RowHeight, &Row, &View);
		const char *pEmpty = Localize("Connecting...");
		if(g_Config.m_SgPresence == 0)
			pEmpty = Localize("Turn on sg_presence to see who is using the client");
		else if(Music.IsConnected())
			pEmpty = Localize("Nobody else is online right now");
		DrawText(Row, pEmpty, 10.0f * Scale, MenuStyle::TextMuted);
	}
	const CSaguasMusic::SPerson *pListening = nullptr;
	for(const CSaguasMusic::SPerson &Person : vPeople)
		if(Person.m_Id == Music.ListeningTo())
			pListening = &Person;

	std::string ClickedId;
	bool RowClicked = false;
	for(int i = 0; i < std::min((int)vPeople.size(), MaxRows); i++)
	{
		const int Index = m_PeopleScroll + i;
		const CSaguasMusic::SPerson &Person = vPeople[Index];
		const bool Active = pListening == &Person;
		View.HSplitTop(RowHeight, &Row, &View);
		Row.h -= 2.0f * Scale;
		if(Active || Index % 2 == 0)
		{
			Graphics()->TextureClear();
			Row.Draw(WithAlpha(Active ? MenuStyle::TabHover : MenuStyle::RowAlt, Alpha), IGraphics::CORNER_ALL, 6.0f * Scale);
		}
		Row.VMargin(6.0f * Scale, &Row);

		CUIRect Name, Song;
		if(Person.m_Sharing)
		{
			Row.VSplitRight(62.0f * Scale, &Row, &Button);
			Button.HMargin(3.0f * Scale, &Button);
			if(DoButton(Button, Active ? Localize("Stop") : Localize("Listen"), Active))
			{
				RowClicked = true;
				ClickedId = Active ? "" : Person.m_Id;
			}
			Row.VSplitRight(6.0f * Scale, &Row, nullptr);
		}
		Row.VSplitLeft(110.0f * Scale, &Name, &Song);
		Name.VSplitRight(6.0f * Scale, &Name, nullptr);
		DrawText(Name, Person.m_aName, 10.5f * Scale, ColorRGBA(1.0f, 1.0f, 1.0f, Person.m_Sharing ? 0.96f : 0.6f));

		if(!Person.m_Sharing)
			str_copy(aBuf, Localize("not sharing"));
		else if(Person.m_aTitle[0] == '\0')
			str_copy(aBuf, Localize("nothing playing"));
		else if(Person.m_aArtist[0] == '\0')
			str_copy(aBuf, Person.m_aTitle);
		else
			str_format(aBuf, sizeof(aBuf), "%s - %s", Person.m_aTitle, Person.m_aArtist);
		DrawText(Song, aBuf, 9.5f * Scale, Person.m_Sharing && Person.m_aTitle[0] != '\0' ? MenuStyle::TextSecondary : MenuStyle::TextMuted);
	}

	View.HSplitBottom(FooterHeight - 3.0f * Scale, nullptr, &Footer);
	if(pListening != nullptr)
	{
		CUIRect Volume, Bar;
		Footer.VSplitRight(130.0f * Scale, &Footer, &Volume);
		Volume.VSplitLeft(48.0f * Scale, &Volume, &Bar);
		str_format(aBuf, sizeof(aBuf), "%s", Localize("Volume"));
		DrawText(Volume, aBuf, 9.0f * Scale, MenuStyle::TextMuted);
		if(Clicked && Bar.Inside(Mouse))
			m_VolumeDragging = true;
		m_VolumeDragging = m_VolumeDragging && AllowInput && Input()->KeyIsPressed(KEY_MOUSE_1);
		if(m_VolumeDragging)
			g_Config.m_SgMusicVolume = std::clamp(round_to_int((Mouse.x - Bar.x) / Bar.w * 100.0f), 0, 100);
		const float BarHeight = 4.0f * Scale;
		const float BarY = Bar.y + (Bar.h - BarHeight) * 0.5f;
		Graphics()->TextureClear();
		Graphics()->DrawRect(Bar.x, BarY, Bar.w, BarHeight, ColorRGBA(1.0f, 1.0f, 1.0f, 0.12f * Alpha), IGraphics::CORNER_ALL, BarHeight * 0.5f);
		if(g_Config.m_SgMusicVolume > 0)
			Graphics()->DrawRect(Bar.x, BarY, std::max(BarHeight, Bar.w * g_Config.m_SgMusicVolume / 100.0f), BarHeight, WithAlpha(MenuStyle::AccentBright, Alpha), IGraphics::CORNER_ALL, BarHeight * 0.5f);
	}
	else
	{
		m_VolumeDragging = false;
	}

	const char *pStatus = Localize("Only the sound of your music app is sent, over a public server.");
	ColorRGBA StatusColor = MenuStyle::TextMuted;
	switch(Music.ShareState())
	{
	case CSaguasMusic::EShareState::NO_APP:
		pStatus = Localize("Could not find the sound of your music app");
		StatusColor = MenuStyle::Warning;
		break;
	case CSaguasMusic::EShareState::UNSUPPORTED:
		pStatus = Localize("This Windows cannot share the music");
		StatusColor = MenuStyle::Danger;
		break;
	case CSaguasMusic::EShareState::READY:
	case CSaguasMusic::EShareState::SENDING:
		{
			const std::vector<std::string> &vNames = Music.ListenerNames();
			const int Num = Music.NumListeners();
			if(Num <= 0)
			{
				pStatus = Localize("Nobody is listening yet");
				StatusColor = MenuStyle::TextMuted;
				break;
			}
			// Three names fit on the line; the rest become a count.
			const int Shown = std::min((int)vNames.size(), 3);
			char aNames[160] = "";
			for(int n = 0; n < Shown; n++)
			{
				if(aNames[0] != '\0')
					str_append(aNames, ", ");
				str_append(aNames, vNames[n].c_str());
			}
			const int Rest = Num - Shown;
			if(Rest > 0)
			{
				char aRest[32];
				str_format(aRest, sizeof(aRest), aNames[0] == '\0' ? "%d" : " +%d", Rest);
				str_append(aNames, aRest);
			}
			str_format(aBuf, sizeof(aBuf), "%s: %s", Localize("Listening to your music"), aNames);
			pStatus = aBuf;
			StatusColor = MenuStyle::Success;
		}
		break;
	case CSaguasMusic::EShareState::OFF:
		if(pListening != nullptr && g_Config.m_SndEnable == 0)
		{
			pStatus = Localize("Turn on the game sound to listen");
			StatusColor = MenuStyle::Warning;
		}
		else if(pListening != nullptr)
		{
			str_format(aBuf, sizeof(aBuf), "%s: %s", Localize("Listening to"), pListening->m_aName);
			pStatus = aBuf;
			StatusColor = MenuStyle::Success;
		}
		break;
	}
	DrawText(Footer, pStatus, 8.5f * Scale, StatusColor);

	// Last: the list may change here.
	if(RowClicked)
		Music.Listen(ClickedId);

	TextRender()->TextColor(OldTextColor);
	TextRender()->TextOutlineColor(OldTextOutline);
}
