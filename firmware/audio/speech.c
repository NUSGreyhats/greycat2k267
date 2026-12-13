#include "speech.h"
#include <ctype.h>
#include <setjmp.h>
#include <string.h>

// The upstream parser assumes successful allocations. A bounded arena and
// non-local error exit keep allocation failures out of that unchecked path.
static union {
    double alignment;
    unsigned char bytes[16384];
} workspace;
static size_t workspace_used;
static jmp_buf workspace_error;

static void *speech_alloc(size_t size)
{
    if (size > sizeof(workspace.bytes) - workspace_used)
        longjmp(workspace_error, 1);
    void *result = workspace.bytes + workspace_used;
    workspace_used += (size + 7u) & ~(size_t)7u;
    return result;
}

#define SPEECH_MALLOC(ctx, size) speech_alloc(size)
#define SPEECH_FREE(ctx, ptr) ((void)0)
#define SPEECH_IMPLEMENTATION
// The unmodified upstream header is included through a SYSTEM include path.
#include <rsynth.h>

// Static state also avoids putting the parser and resonators on core 0's stack.
static struct tts_darray_t phones;
static struct tts_darray_t elements;
static struct tts_klatt_t synthesizer;

size_t speech_render(const char *text, int16_t *samples, size_t capacity)
{
    if (!text || !samples || !capacity)
        return 0;
    size_t length = strlen(text);
    if (!length || length > SPEECH_MAX_TEXT)
        return 0;
    int letters = 0;
    for (size_t i = 0; i < length; ++i)
    {
        unsigned char ch = (unsigned char)text[i];
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z'))
            ++letters;
        else if (!strchr(" .,!?'-", ch))
            return 0;
    }
    if (!letters)
        return 0;

    workspace_used = 0;
    memset(&workspace, 0, sizeof(workspace));
    memset(&phones, 0, sizeof(phones));
    memset(&elements, 0, sizeof(elements));
    if (setjmp(workspace_error))
        return 0;
    tts_darray_init(&phones, NULL);
    tts_darray_init(&elements, NULL);
    tts_xlate_string(text, &phones, NULL);
    // The phoneme lookup reads one character ahead. Explicitly terminate it.
    int phone_count = phones.mUsed;
    tts_darray_put(&phones, 0);
    int frames = tts_phone_to_elm(phones.mData, phone_count, &elements);
    if (frames <= 0 || (size_t)frames > capacity / 110u || elements.mUsed % 3)
        return 0;

    int element_count = elements.mUsed;
    // The upstream stress lookahead needs padding beyond the final element.
    for (int i = 0; i < 8; ++i)
        tts_darray_put(&elements, 0);
    tts_klatt_init(&synthesizer);
    tts_klatt_initsynth(&synthesizer, element_count, (unsigned char *)elements.mData);
    size_t used = 0;
    while (synthesizer.mElementIndex < element_count)
    {
        size_t next = (unsigned char)elements.mData[synthesizer.mElementIndex + 1] *
                      (size_t)synthesizer.mNspFr;
        if (next > capacity - used)
            return 0;
        int count = tts_klatt_synth(&synthesizer, (int)next, samples + used);
        if (count < 0 || (size_t)count != next)
            return 0;
        used += (size_t)count;
    }
    return used;
}
