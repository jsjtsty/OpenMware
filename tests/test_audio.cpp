#include "audio/audio.h"

#include <cstdio>

int main() {
	omw::AudioEngine audio; // No device, so update() advances playback deterministically.
	auto pcm = std::make_shared<omw::Pcm>();
	pcm->data.resize(2 * pcm->rate);
	const int a = audio.create_voice(pcm);
	const int b = audio.create_voice(pcm);
	int failures = 0;
	auto check = [&](bool ok, const char* message) {
		if (!ok) {
			std::fprintf(stderr, "%s\n", message);
			++failures;
		}
	};

	audio.set_loop(a, -1, 0, 0);
	audio.play(a);
	audio.set_volume(a, 0, 300, 0, true);
	audio.update(250);
	check(audio.is_playing(a), "Track stopped before fade completed");
	audio.update(50);
	check(!audio.is_playing(a) && !audio.has_pcm(a), "Faded track still playing or retaining samples");

	audio.set_pcm(b, pcm);
	audio.play(b);
	audio.set_volume(b, 0, 300, 0, true);
	audio.update(300);
	audio.set_pcm(a, pcm);
	audio.set_volume(a, 1, 0, 0, true);
	audio.play(a);
	check(audio.is_playing(a) && !audio.is_playing(b) && audio.position_ms(a) == 0, "Reselection failed");

	audio.set_volume(a, 0, 300, 0, true);
	audio.update(100);
	audio.set_volume(a, 1, 100, 0, true);
	audio.update(200);
	check(audio.is_playing(a) && audio.volume(a) == 1, "Interrupted fade stopped playback");
	audio.set_volume(a, 0, 0, 0, true);
	audio.update(50);
	check(audio.is_playing(a), "Instant mute stopped playback");
	audio.set_volume(a, 1, 0, 0);
	audio.set_volume(a, 0, 100, 0);
	audio.update(100);
	check(audio.is_playing(a), "Movie fade stopped playback");
	return failures != 0;
}
