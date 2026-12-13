#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool on[2];
    uint8_t active, fired, blocked;
    uint64_t started_us[2];
} LedPetState;

// Preserve latched choices; block latch timers for entry-held buttons until release.
void led_pet_enter(LedPetState *state);
void led_pet_update(LedPetState *state, uint8_t held, uint64_t now_us);
// A pressed eye lights immediately, independently of its persistent latch.
uint8_t led_pet_output(const LedPetState *state, uint8_t held);
// A smooth two-second breath: one second up, one second down.
uint8_t led_breath_level(uint64_t elapsed_us);
bool led_pong_left(uint64_t elapsed_us);
// Physical left/right bitmask; zero means the idle pattern is dark.
uint8_t led_reaction_pattern(uint64_t elapsed_us);
