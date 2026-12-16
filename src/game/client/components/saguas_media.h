#ifndef GAME_CLIENT_COMPONENTS_SAGUAS_MEDIA_H
#define GAME_CLIENT_COMPONENTS_SAGUAS_MEDIA_H

#include <base/types.h>

#include <engine/graphics.h>

#include <game/client/component.h>

#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

class CSaguasMedia : public CComponent
{
public:
	CSaguasMedia();
	~CSaguasMedia() override;

	void OnInit() override;
	void OnShutdown() override;
	void OnReset() override;
	void OnUpdate() override;
	void OnRender() override;

	int Sizeof() const override { return sizeof(*this); }

private:
	struct SMediaState
	{
		bool m_Available = false;
		bool m_Active = false;
		bool m_Playing = false;
		bool m_CanToggle = false;
		bool m_CanNext = false;
		bool m_CanPrev = false;
		bool m_CanSeek = false;
		double m_Duration = 0.0;
		double m_Position = 0.0;
		int64_t m_TimestampMs = 0;
		uint64_t m_CoverSerial = 0;
		int m_CoverWidth = 0;
		int m_CoverHeight = 0;
		char m_aTitle[192] = "";
		char m_aArtist[192] = "";
		std::vector<uint8_t> m_vCover;
	};

	class CProvider;

	void StopProvider();
	void UpdateCursor();
	void RestoreCursor();
	void UploadCover(const SMediaState &State);
	void RenderCompact(float Alpha, float Scale);
	void RenderExpanded(const SMediaState &State, float Alpha, float Scale, bool ChatActive);

	std::unique_ptr<CProvider> m_pProvider;
	std::mutex m_StateMutex;
	SMediaState m_State;
	uint64_t m_UploadedCoverSerial = 0;

	IGraphics::CTextureHandle m_LogoTexture;
	IGraphics::CTextureHandle m_CoverTexture;

	float m_Transition = 0.0f;
	int64_t m_LastFrameNs = 0;

	bool m_CursorTaken = false;
	bool m_PrevRelativeMouse = false;
	int m_PrevCursorVisible = 1;

	bool m_Seeking = false;
	double m_SeekPreview = 0.0;
};

#endif // GAME_CLIENT_COMPONENTS_SAGUAS_MEDIA_H
