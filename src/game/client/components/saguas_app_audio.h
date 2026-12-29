#ifndef GAME_CLIENT_COMPONENTS_SAGUAS_APP_AUDIO_H
#define GAME_CLIENT_COMPONENTS_SAGUAS_APP_AUDIO_H

#include <cstdint>
#include <memory>
#include <vector>

/* Records the sound of a single app (Windows process loopback). It never
 * records the whole system: other apps, such as voice calls, stay private.
 * Every method must be called from the same thread. */
class CSaguasAppAudio
{
public:
	static constexpr int SAMPLE_RATE = 48000;

	CSaguasAppAudio();
	~CSaguasAppAudio();
	CSaguasAppAudio(const CSaguasAppAudio &) = delete;
	CSaguasAppAudio &operator=(const CSaguasAppAudio &) = delete;

	// Finds the process that plays sound for the app of a media session.
	// Returns 0 if there is none.
	unsigned long FindProcess(const char *pAppId);

	bool Open(unsigned long ProcessId);
	void Close();
	// Waits up to TimeoutMs and appends stereo 48 kHz samples. Returns false
	// when the recording broke.
	bool Read(std::vector<int16_t> &vSamples, int TimeoutMs);

private:
	class CImpl;
	std::unique_ptr<CImpl> m_pImpl;
};

#endif
