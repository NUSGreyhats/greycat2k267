#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    FEEDBACK_NONE = -1,
    FEEDBACK_PET, FEEDBACK_REACTION, FEEDBACK_MEMORY, FEEDBACK_UART, FEEDBACK_MENU,
    FEEDBACK_NAME, FEEDBACK_PONG, FEEDBACK_IMAGE, FEEDBACK_PORTRAIT, FEEDBACK_LANDSCAPE
} FeedbackDestination;

// Seed startup silently; notifications occur only on later destination changes.
void feedback_init(FeedbackDestination destination);
void feedback_destination(FeedbackDestination destination);
void feedback_announce(FeedbackDestination announcement);
void feedback_suspend(void);
// Run after button actions, so a meow wins over its button chirp.
void feedback_update(uint8_t pressed_buttons, bool allow_speech);
