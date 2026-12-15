#ifndef GAME_CLIENT_COMPONENTS_SAGUAS_BADGE_H
#define GAME_CLIENT_COMPONENTS_SAGUAS_BADGE_H

#include <engine/graphics.h>

#include <game/client/component.h>

/**
 * Client badge shared by all users of this client build.
 *
 * The local player is always considered a client user. Other players are
 * detected through invisible markers that are added to the client info sent
 * to the server:
 *
 * - 0.6 protocol: high byte of the custom body/feet colors. The renderer only
 *   uses the lower 24 bits, so the visible colors do not change.
 * - 0.7 protocol: zero-width marker appended to the clan when it fits in the
 *   protocol's clan limit (the 0.7 server does not preserve the color high
 *   bytes).
 */
class CSaguasBadge : public CComponent
{
public:
	static constexpr int COLOR_MARKER_BODY = 0xA5;
	static constexpr int COLOR_MARKER_FEET = 0x5A;
	static constexpr const char *CLAN_MARKER = "\xE2\x80\x8B\xE2\x80\x8B";

	void OnInit() override;
	void OnUpdate() override;
	void OnShutdown() override;
	int Sizeof() const override { return sizeof(*this); }

	IGraphics::CTextureHandle Texture() const { return m_Texture; }
	bool IsClient(int ClientId) const;

	static void DecorateColors(int &ColorBody, int &ColorFeet);
	static bool HasColorMarker(int ColorBody, int ColorFeet);
	static void AddClanMarker(const char *pClan, char *pBuffer, int BufferSize);
	static bool StripClanMarker(char *pClan);

private:
	IGraphics::CTextureHandle m_Texture;
};

#endif
