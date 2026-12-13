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

bool audio_is_playing(void);

// Call once per main-loop pass: releases GP25 when playback has finished.
void audio_update(void);
