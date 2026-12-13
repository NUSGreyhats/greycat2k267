#pragma once

/*
 * What the OLED shows for each TARGET mode. target.c fills a DisplayView each
 * loop pass; display_update() redraws only when the view changes, so an idle
 * screen costs nothing and the panel is not resent needlessly.
 *
 * UART lab deliberately shows only the test number, never baud rate, framing
 * or message text: those are what participants must discover.
 */
#include <stdbool.h>
#include <stdint.h>

typedef enum
{
    VIEW_PET,
    VIEW_REACTION,
    VIEW_MEMORY,
    VIEW_UART_LAB,
    VIEW_MENU,
    VIEW_NAME,
    VIEW_IMAGE
} ViewMode;

typedef enum
{
    PHASE_IDLE,      // waiting for A to start
    PHASE_WAITING,   // reaction: wait for both eyes
    PHASE_GO,        // reaction: eyes lit, press B
    PHASE_WATCH,     // memory: sequence playing
    PHASE_YOUR_TURN  // memory: repeat the sequence
} ViewPhase;

typedef enum
{
    NOTE_NONE,
    NOTE_TOO_EARLY,  // reaction
    NOTE_RESULT,     // reaction: last_ms is valid
    NOTE_TIMED_OUT,  // reaction
    NOTE_WRONG,      // memory: score is valid
    NOTE_PERFECT     // memory: all 32 rounds
} ViewNote;

typedef struct
{
    uint8_t mode;  // ViewMode
    uint8_t phase; // ViewPhase
    uint8_t note;  // ViewNote, the outcome of the last finished round
    bool eye_a, eye_b;
    bool unlocked; // show the "unlocked" screen over any mode
    uint8_t uart_test, uart_test_count;
    uint8_t memory_position, memory_length, memory_score;
    uint32_t last_ms, best_ms; // reaction times; best_ms 0 = none yet
    uint32_t menu_revision;
    uint8_t tool_state, tool_progress, tool_bits, tool_stops;
    bool tool_armed, tool_reading, tool_supported, tool_auto;
    char tool_parity;
    uint32_t tool_baud, tool_errors, tool_overruns;
} DisplayView;

// Starts the boot splash ("Hello I'm GreyCat") for about 1.5 s.
void display_init(uint64_t now_us);
// Shared welcome artwork for the startup splash and persistent Name screen.
void display_draw_name(void);
void display_name_changed(void);

void display_update(const DisplayView *view, uint64_t now_us);
