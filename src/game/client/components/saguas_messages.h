#ifndef GAME_CLIENT_COMPONENTS_SAGUAS_MESSAGES_H
#define GAME_CLIENT_COMPONENTS_SAGUAS_MESSAGES_H

#include <game/client/component.h>

#include <memory>

class IHttpRequest;

/* Shows the messages of the SAGUAS team in the chat. They come from the
 * achievements server and are only drawn here, the game server never sees them. */
class CSaguasMessages : public CComponent
{
public:
	CSaguasMessages() = default;
	~CSaguasMessages() override;
	int Sizeof() const override { return sizeof(*this); }

	CSaguasMessages(const CSaguasMessages &) = delete;
	CSaguasMessages &operator=(const CSaguasMessages &) = delete;

	void OnUpdate() override;
	void OnStateChange(int NewState, int OldState) override;

private:
	void Ask();
	void HandleResponse();

	std::shared_ptr<IHttpRequest> m_pRequest;
	int64_t m_NextRequest = 0;
};

#endif
