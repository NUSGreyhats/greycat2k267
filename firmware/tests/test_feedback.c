#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "../audio/audio.h"
#include "../audio/feedback.h"

static bool playing;
static unsigned int speech_count;
static char last_phrase[32];

bool audio_is_playing(void) { return playing; }
bool audio_play_chirp(void) { return false; }
AudioSpeechResult audio_say(const char *text)
{
    assert(!playing);
    snprintf(last_phrase, sizeof last_phrase, "%s", text);
    ++speech_count;
    playing = true;
    return AUDIO_SPEECH_OK;
}

int main(void)
{
    feedback_init(FEEDBACK_MENU);
    feedback_destination(FEEDBACK_IMAGE);
    feedback_update(0, true);
    assert(speech_count == 1 && !strcmp(last_phrase, "six seven"));
    feedback_update(0, true);
    assert(speech_count == 1);
    playing = false;
    feedback_update(0, true);
    assert(speech_count == 2 && !strcmp(last_phrase, "six seven"));
    feedback_destination(FEEDBACK_MENU);
    playing = false;
    feedback_update(0, true);
    assert(speech_count == 3 && !strcmp(last_phrase, "Menu"));
    playing = false;
    feedback_update(0, true);
    assert(speech_count == 3);
    feedback_destination(FEEDBACK_IMAGE);
    feedback_suspend();
    feedback_update(0, true);
    assert(speech_count == 3);
    puts("PASS: 67 speech repeats only while active");
    return 0;
}
