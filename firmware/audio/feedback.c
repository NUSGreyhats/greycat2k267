#include "feedback.h"
#include "audio.h"

static FeedbackDestination current = FEEDBACK_NONE, pending = FEEDBACK_NONE;
static const char *const labels[] = {
    "LED pet", "Reaction", "Memory", "UART lab", "Menu", "Name", "Pong", "six seven",
    "Portrait", "Landscape"
};

void feedback_init(FeedbackDestination destination)
{
    current = destination;
    pending = FEEDBACK_NONE;
}

void feedback_announce(FeedbackDestination destination)
{
    if (destination >= FEEDBACK_PET && destination <= FEEDBACK_LANDSCAPE)
        pending = destination;
}

void feedback_destination(FeedbackDestination destination)
{
    if (current != destination)
    {
        current = destination;
        feedback_announce(destination);
    }
}

void feedback_suspend(void)
{
    feedback_init(FEEDBACK_NONE);
}

void feedback_update(uint8_t pressed_buttons, bool allow_speech)
{
    if (pressed_buttons & 3u)
        audio_play_chirp(); // Busy audio is protected; chirps are never queued.
    if (!allow_speech || audio_is_playing())
        return;
    if (pending == FEEDBACK_NONE && current == FEEDBACK_IMAGE)
        pending = FEEDBACK_IMAGE;
    if (pending == FEEDBACK_NONE)
        return;
    AudioSpeechResult result = audio_say(labels[pending]);
    if (result != AUDIO_SPEECH_BUSY)
        pending = FEEDBACK_NONE;
}
