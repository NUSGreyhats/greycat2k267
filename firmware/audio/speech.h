#pragma once
#include <stddef.h>
#include <stdint.h>

#define SPEECH_SAMPLE_RATE 11025u
#define SPEECH_MAX_SAMPLES (4u * SPEECH_SAMPLE_RATE)
#define SPEECH_MAX_TEXT 80u

// Experimental English formant synthesis; mono signed PCM, no recordings.
// Returns zero for invalid input, excessive duration, or exhausted workspace.
// Called only on core 0, while the audio player is idle.
size_t speech_render(const char *text, int16_t *samples, size_t capacity);
