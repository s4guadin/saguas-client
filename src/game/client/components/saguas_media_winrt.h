#ifndef GAME_CLIENT_COMPONENTS_SAGUAS_MEDIA_WINRT_H
#define GAME_CLIENT_COMPONENTS_SAGUAS_MEDIA_WINRT_H

// Minimal Windows Runtime ABI declarations for the media session APIs used by
// the Saguas media player, plus the storage stream interfaces needed to read
// cover art. The MinGW headers for the Windows.Media.Control namespace are not
// available in the toolchain used to build the client, the generated
// windows.foundation.h header cannot be included with GCC because it defines
// some generic interface specializations twice, and inspectable.h pulls in
// ole2.h, whose COM IStorage collides with the client's own IStorage
// interface. Keeping the declarations local avoids all of these problems and
// confines the WinRT usage to one translation unit.

#if defined(_WIN32)

#include <windows.h>

#ifndef RPC_E_CHANGED_MODE
#define RPC_E_CHANGED_MODE ((HRESULT)0x80010106L)
#endif

typedef enum RO_INIT_TYPE
{
	RO_INIT_SINGLETHREADED = 0,
	RO_INIT_MULTITHREADED = 1,
} RO_INIT_TYPE;

typedef struct HSTRING__ *HSTRING;

extern "C" {
HRESULT WINAPI WindowsCreateString(const wchar_t *pSourceString, UINT32 Length, HSTRING *pString);
HRESULT WINAPI WindowsDeleteString(HSTRING String);
const wchar_t *WINAPI WindowsGetStringRawBuffer(HSTRING String, UINT32 *pLength);
HRESULT WINAPI RoInitialize(RO_INIT_TYPE InitType);
void WINAPI RoUninitialize();
HRESULT WINAPI RoGetActivationFactory(HSTRING ActivatableClassId, REFIID InterfaceId, void **ppFactory);
}

namespace SaguasWinRT
{
	// The COM base interface is declared locally because the MinGW
	// unknwn.h/inspectable.h headers pull in ole2.h/objidl.h, whose COM
	// IStorage collides with the client's own IStorage interface.
	struct SgUnknown
	{
		virtual HRESULT STDMETHODCALLTYPE QueryInterface(REFIID InterfaceId, void **ppObject) = 0;
		virtual ULONG STDMETHODCALLTYPE AddRef() = 0;
		virtual ULONG STDMETHODCALLTYPE Release() = 0;
	};

	struct IInspectable : SgUnknown
	{
		virtual HRESULT STDMETHODCALLTYPE GetIids(ULONG *pIidCount, IID **ppIids) = 0;
		virtual HRESULT STDMETHODCALLTYPE GetRuntimeClassName(HSTRING *pClassName) = 0;
		virtual HRESULT STDMETHODCALLTYPE GetTrustLevel(INT32 *pTrustLevel) = 0;
	};

	struct IAsyncInfo : IInspectable
	{
		virtual HRESULT STDMETHODCALLTYPE get_Id(UINT32 *pId) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_Status(INT32 *pStatus) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_ErrorCode(HRESULT *pErrorCode) = 0;
		virtual HRESULT STDMETHODCALLTYPE Cancel() = 0;
		virtual HRESULT STDMETHODCALLTYPE Close() = 0;
	};

	template<typename TResult>
	struct IAsyncOperation : IInspectable
	{
		virtual HRESULT STDMETHODCALLTYPE put_Completed(void *pHandler) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_Completed(void **ppHandler) = 0;
		virtual HRESULT STDMETHODCALLTYPE GetResults(TResult *pResults) = 0;
	};

	template<typename TResult, typename TProgress>
	struct IAsyncOperationWithProgress : IInspectable
	{
		virtual HRESULT STDMETHODCALLTYPE put_Progress(void *pHandler) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_Progress(void **ppHandler) = 0;
		virtual HRESULT STDMETHODCALLTYPE put_Completed(void *pHandler) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_Completed(void **ppHandler) = 0;
		virtual HRESULT STDMETHODCALLTYPE GetResults(TResult *pResults) = 0;
	};

	struct IBuffer;
	struct IBufferFactory;
	struct IInputStream;
	struct IRandomAccessStream;
	struct IRandomAccessStreamReference;
	struct IBufferByteAccess;

	struct IBuffer : IInspectable
	{
		virtual HRESULT STDMETHODCALLTYPE get_Capacity(UINT32 *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_Length(UINT32 *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE put_Length(UINT32 Value) = 0;
	};

	struct IBufferFactory : IInspectable
	{
		virtual HRESULT STDMETHODCALLTYPE Create(UINT32 Capacity, IBuffer **ppValue) = 0;
	};

	struct IInputStream : IInspectable
	{
		virtual HRESULT STDMETHODCALLTYPE ReadAsync(IBuffer *pBuffer, UINT32 Count, INT32 Options, IAsyncOperationWithProgress<IBuffer *, UINT32> **ppOperation) = 0;
	};

	struct IRandomAccessStream : IInspectable
	{
		virtual HRESULT STDMETHODCALLTYPE get_Size(UINT64 *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE put_Size(UINT64 Value) = 0;
		virtual HRESULT STDMETHODCALLTYPE GetInputStreamAt(UINT64 Position, IInputStream **ppStream) = 0;
	};

	struct IRandomAccessStreamReference : IInspectable
	{
		virtual HRESULT STDMETHODCALLTYPE OpenReadAsync(IAsyncOperation<IInspectable *> **ppOperation) = 0;
	};

	struct IBufferByteAccess : SgUnknown
	{
		virtual HRESULT STDMETHODCALLTYPE Buffer(BYTE **ppValue) = 0;
	};

	struct IGlobalSystemMediaTransportControlsSession;
	struct IGlobalSystemMediaTransportControlsSessionMediaProperties;
	struct IGlobalSystemMediaTransportControlsSessionPlaybackInfo;
	struct IGlobalSystemMediaTransportControlsSessionPlaybackControls;
	struct IGlobalSystemMediaTransportControlsSessionTimelineProperties;

	struct IGlobalSystemMediaTransportControlsSessionManagerStatics : IInspectable
	{
		virtual HRESULT STDMETHODCALLTYPE RequestAsync(IAsyncOperation<IInspectable *> **ppOperation) = 0;
	};

	struct IGlobalSystemMediaTransportControlsSessionManager : IInspectable
	{
		virtual HRESULT STDMETHODCALLTYPE GetCurrentSession(IGlobalSystemMediaTransportControlsSession **ppSession) = 0;
	};

	struct IGlobalSystemMediaTransportControlsSession : IInspectable
	{
		virtual HRESULT STDMETHODCALLTYPE get_SourceAppUserModelId(HSTRING *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE TryGetMediaPropertiesAsync(IAsyncOperation<IInspectable *> **ppOperation) = 0;
		virtual HRESULT STDMETHODCALLTYPE GetTimelineProperties(IGlobalSystemMediaTransportControlsSessionTimelineProperties **ppValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE GetPlaybackInfo(IGlobalSystemMediaTransportControlsSessionPlaybackInfo **ppValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE TryPlayAsync(IAsyncOperation<BYTE> **ppOperation) = 0;
		virtual HRESULT STDMETHODCALLTYPE TryPauseAsync(IAsyncOperation<BYTE> **ppOperation) = 0;
		virtual HRESULT STDMETHODCALLTYPE TryStopAsync(IAsyncOperation<BYTE> **ppOperation) = 0;
		virtual HRESULT STDMETHODCALLTYPE TryRecordAsync(IAsyncOperation<BYTE> **ppOperation) = 0;
		virtual HRESULT STDMETHODCALLTYPE TryFastForwardAsync(IAsyncOperation<BYTE> **ppOperation) = 0;
		virtual HRESULT STDMETHODCALLTYPE TryRewindAsync(IAsyncOperation<BYTE> **ppOperation) = 0;
		virtual HRESULT STDMETHODCALLTYPE TrySkipNextAsync(IAsyncOperation<BYTE> **ppOperation) = 0;
		virtual HRESULT STDMETHODCALLTYPE TrySkipPreviousAsync(IAsyncOperation<BYTE> **ppOperation) = 0;
		virtual HRESULT STDMETHODCALLTYPE TryChangeChannelUpAsync(IAsyncOperation<BYTE> **ppOperation) = 0;
		virtual HRESULT STDMETHODCALLTYPE TryChangeChannelDownAsync(IAsyncOperation<BYTE> **ppOperation) = 0;
		virtual HRESULT STDMETHODCALLTYPE TryTogglePlayPauseAsync(IAsyncOperation<BYTE> **ppOperation) = 0;
		virtual HRESULT STDMETHODCALLTYPE TryChangeAutoRepeatModeAsync(INT32 Mode, IAsyncOperation<BYTE> **ppOperation) = 0;
		virtual HRESULT STDMETHODCALLTYPE TryChangePlaybackRateAsync(double Rate, IAsyncOperation<BYTE> **ppOperation) = 0;
		virtual HRESULT STDMETHODCALLTYPE TryChangeShuffleActiveAsync(BYTE Active, IAsyncOperation<BYTE> **ppOperation) = 0;
		virtual HRESULT STDMETHODCALLTYPE TryChangePlaybackPositionAsync(INT64 Position, IAsyncOperation<BYTE> **ppOperation) = 0;
	};

	struct IGlobalSystemMediaTransportControlsSessionMediaProperties : IInspectable
	{
		virtual HRESULT STDMETHODCALLTYPE get_Title(HSTRING *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_Subtitle(HSTRING *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_AlbumArtist(HSTRING *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_Artist(HSTRING *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_AlbumTitle(HSTRING *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_TrackNumber(INT32 *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_Genres(IInspectable **ppValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_AlbumTrackCount(INT32 *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_PlaybackType(IInspectable **ppValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_Thumbnail(IRandomAccessStreamReference **ppValue) = 0;
	};

	struct IGlobalSystemMediaTransportControlsSessionPlaybackInfo : IInspectable
	{
		virtual HRESULT STDMETHODCALLTYPE get_Controls(IGlobalSystemMediaTransportControlsSessionPlaybackControls **ppValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_PlaybackStatus(INT32 *pValue) = 0;
	};

	struct IGlobalSystemMediaTransportControlsSessionPlaybackControls : IInspectable
	{
		virtual HRESULT STDMETHODCALLTYPE get_IsPlayEnabled(BYTE *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_IsPauseEnabled(BYTE *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_IsStopEnabled(BYTE *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_IsRecordEnabled(BYTE *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_IsFastForwardEnabled(BYTE *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_IsRewindEnabled(BYTE *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_IsNextEnabled(BYTE *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_IsPreviousEnabled(BYTE *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_IsChannelUpEnabled(BYTE *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_IsChannelDownEnabled(BYTE *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_IsPlayPauseToggleEnabled(BYTE *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_IsShuffleEnabled(BYTE *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_IsRepeatEnabled(BYTE *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_IsPlaybackRateEnabled(BYTE *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_IsPlaybackPositionEnabled(BYTE *pValue) = 0;
	};

	struct IGlobalSystemMediaTransportControlsSessionTimelineProperties : IInspectable
	{
		virtual HRESULT STDMETHODCALLTYPE get_StartTime(INT64 *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_EndTime(INT64 *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_MinSeekTime(INT64 *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_MaxSeekTime(INT64 *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_Position(INT64 *pValue) = 0;
		virtual HRESULT STDMETHODCALLTYPE get_LastUpdatedTime(INT64 *pValue) = 0;
	};

	// asyncinfo.h only declares the IID; the definition is not provided unless
	// INITGUID is set, so keep our own constant instead of linking against it.
	inline const GUID IID_SgAsyncInfo = {0x00000036, 0x0000, 0x0000, {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};

	inline const GUID IID_IGlobalSystemMediaTransportControlsSessionManagerStatics = {0x2050c4ee, 0x11a0, 0x57de, {0xae, 0xd7, 0xc9, 0x7c, 0x70, 0x33, 0x82, 0x45}};
	inline const GUID IID_IGlobalSystemMediaTransportControlsSessionManager = {0xcace8eac, 0xe86e, 0x504a, {0xab, 0x31, 0x5f, 0xf8, 0xff, 0x1b, 0xce, 0x49}};
	inline const GUID IID_IGlobalSystemMediaTransportControlsSession = {0x7148c835, 0x9b14, 0x5ae2, {0xab, 0x85, 0xdc, 0x9b, 0x1c, 0x14, 0xe1, 0xa8}};
	inline const GUID IID_IGlobalSystemMediaTransportControlsSessionMediaProperties = {0x68856cf6, 0xadb4, 0x54b2, {0xac, 0x16, 0x05, 0x83, 0x79, 0x07, 0xac, 0xb6}};
	inline const GUID IID_IGlobalSystemMediaTransportControlsSessionPlaybackInfo = {0x94b4b6cf, 0xe8ba, 0x51ad, {0x87, 0xa7, 0xc1, 0x0a, 0xde, 0x10, 0x61, 0x27}};
	inline const GUID IID_IGlobalSystemMediaTransportControlsSessionPlaybackControls = {0x6501a3e6, 0xbc7a, 0x503a, {0xbb, 0x1b, 0x68, 0xf1, 0x58, 0xf3, 0xfb, 0x03}};
	inline const GUID IID_IGlobalSystemMediaTransportControlsSessionTimelineProperties = {0xede34136, 0x6f25, 0x588d, {0x8e, 0xcf, 0xea, 0x5b, 0x67, 0x35, 0xaa, 0xa5}};

	inline const GUID IID_IBuffer = {0x905a0fe0, 0xbc53, 0x11df, {0x8c, 0x49, 0x00, 0x1e, 0x4f, 0xc6, 0x86, 0xda}};
	inline const GUID IID_IBufferFactory = {0x71af914d, 0xc10f, 0x484b, {0xbc, 0x50, 0x14, 0xbc, 0x62, 0x3b, 0x3a, 0x27}};
	inline const GUID IID_IInputStream = {0x905a0fe2, 0xbc53, 0x11df, {0x8c, 0x49, 0x00, 0x1e, 0x4f, 0xc6, 0x86, 0xda}};
	inline const GUID IID_IRandomAccessStream = {0x905a0fe1, 0xbc53, 0x11df, {0x8c, 0x49, 0x00, 0x1e, 0x4f, 0xc6, 0x86, 0xda}};
	inline const GUID IID_IRandomAccessStreamReference = {0x33ee3134, 0x1dd6, 0x4e3a, {0x80, 0x67, 0xd1, 0xc1, 0x62, 0xe8, 0x64, 0x2b}};
	inline const GUID IID_IBufferByteAccess = {0x905a0fef, 0xbc53, 0x11df, {0x8c, 0x49, 0x00, 0x1e, 0x4f, 0xc6, 0x86, 0xda}};

	enum InputStreamOptions
	{
		INPUT_STREAM_OPTIONS_NONE = 0,
		INPUT_STREAM_OPTIONS_PARTIAL = 1,
		INPUT_STREAM_OPTIONS_READ_AHEAD = 2,
	};
} // namespace SaguasWinRT

#endif // _WIN32

#endif // GAME_CLIENT_COMPONENTS_SAGUAS_MEDIA_WINRT_H
