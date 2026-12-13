#pragma once

/*
 * Sampled audio on the GreyCat buzzer (BZ1 on GP25, a passive 2.7 kHz
 * electromagnetic buzzer wired straight to the pin, no transistor).
 *
 * GP25 runs PWM at about 586 kHz with 8-bit duty steps; a DMA channel paced by
 * a DMA timer writes one sample per tick, so playback uses no CPU time and
 * does not touch core 1 (the OLED worker). The buzzer's slow mechanics smooth
 * the PWM into sound. Afterwards GP25 returns to an undriven input.
 *
 * Volume is fixed when the samples are generated (audio/wav_to_samples.py
 * --peak/--drive). The meow is generated at maximum loudness (full duty
 * swing, soft-clipped); keep clips short, as the pin drives the coil directly.
 */
#include <stdbool.h>

// Start the meow. Returns false if a sound is already playing.
bool audio_play_meow(void);
// Quiet 25 ms, 2.7 kHz feedback tone. Does not interrupt or queue behind audio.
bool audio_play_chirp(void);

typedef enum {
    AUDIO_SPEECH_OK,
    AUDIO_SPEECH_BUSY,
    AUDIO_SPEECH_INVALID,
    AUDIO_SPEECH_UNAVAILABLE
} AudioSpeechResult;

// Synthesizes a short English phrase on core 0 before starting DMA playback.
AudioSpeechResult audio_say(const char *text);

bool audio_is_playing(void);

// Call once per main-loop pass: releases GP25 when playback has finished.
void audio_update(void);
