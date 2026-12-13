// Host-only boundary and recovery tests; see audio/README.md for the command.
#include "speech.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static int16_t guarded[SPEECH_MAX_SAMPLES + 2];

static size_t render(const char *text, size_t capacity)
{
    assert(capacity <= SPEECH_MAX_SAMPLES);
    guarded[0] = 12345;
    guarded[capacity + 1] = -12345;
    size_t count = speech_render(text, guarded + 1, capacity);
    assert(count <= capacity);
    assert(guarded[0] == 12345 && guarded[capacity + 1] == -12345);
    return count;
}

int main(void)
{
    const char *demo = "Hello. I am Grey Cat.";
    size_t count = render(demo, SPEECH_MAX_SAMPLES);
    assert(count > SPEECH_SAMPLE_RATE && count < SPEECH_MAX_SAMPLES);
    int has_sound = 0;
    for (size_t i = 0; i < count; ++i)
        has_sound |= guarded[i + 1] != 0;
    assert(has_sound);
    // The engine intentionally retains its noise seed between utterances.
    // Duration is stable; fricative PCM need not be bit-identical.
    assert(render(demo, SPEECH_MAX_SAMPLES) == count);

    const char *invalid[] = {NULL, "", "  ", ".!?", "123", "hello [foo]", "hi\xff"};
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i)
        assert(render(invalid[i], SPEECH_MAX_SAMPLES) == 0);
    assert(speech_render(demo, NULL, SPEECH_MAX_SAMPLES) == 0);
    char too_long[SPEECH_MAX_TEXT + 2];
    memset(too_long, 'a', sizeof(too_long) - 1);
    too_long[sizeof(too_long) - 1] = 0;
    assert(render(too_long, SPEECH_MAX_SAMPLES) == 0);
    assert(render("hello hello hello hello hello hello hello hello hello hello", SPEECH_MAX_SAMPLES) == 0);
    for (size_t capacity = 0; capacity < 5000; capacity += 109)
        assert(render(demo, capacity) == 0);

    // Exercise parser expansion and recovery using deterministic ASCII inputs.
    const char alphabet[] = "abcdefghijklmnopqrstuvwxyz ABCDEFGHIJKLMNOPQRSTUVWXYZ.,!?'-";
    unsigned state = 1;
    for (unsigned trial = 0; trial < 300; ++trial)
    {
        char text[SPEECH_MAX_TEXT + 1];
        unsigned length = trial % SPEECH_MAX_TEXT + 1;
        for (unsigned i = 0; i < length; ++i)
        {
            state = state * 1664525u + 1013904223u;
            text[i] = alphabet[state % (sizeof(alphabet) - 1)];
        }
        text[length] = 0;
        render(text, SPEECH_MAX_SAMPLES);
    }
    assert(render(demo, SPEECH_MAX_SAMPLES) == count);
    puts("PASS: speech PCM, duration, validation, capacity guards, parser stress and recovery");
    return 0;
}
