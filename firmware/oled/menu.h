#pragma once

/*
 * Menu mode (the 5th MODE): the MicroPython demo's menu, ported to C.
 * Items: Name, application modes, 67, Pong and Rotate.
 *
 * Buttons are bit masks: bit 0 = A (bottom-left, GP19), bit 1 = B (bottom-right,
 * GP20). MODE is handled by target.c and always leaves the menu.
 *   List:      A = next item, B = select.
 *   Pong:      hold A = paddle down, hold B = paddle up, hold A+B = back to menu.
 *   Game over: B = back to menu.        67: B = back to menu.
 *
 * The selected item and Pong scores are also printed on the USB console.
 */
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    MENU_ACTION_NONE,
    MENU_ACTION_PET,
    MENU_ACTION_UART,
    MENU_ACTION_REACTION,
    MENU_ACTION_MEMORY,
    MENU_ACTION_NAME,
    MENU_ACTION_67
} MenuAction;

typedef enum {
    MENU_EVENT_NONE, MENU_EVENT_MENU, MENU_EVENT_NAME, MENU_EVENT_PONG,
    MENU_EVENT_IMAGE, MENU_EVENT_PORTRAIT, MENU_EVENT_LANDSCAPE
} MenuEvent;

MenuEvent menu_take_event(void);
MenuEvent menu_destination(void);

// Consume a selected application/tool request. target.c owns the transition.
MenuAction menu_take_action(void);

// Call on menu entry. Stops the previous mode's LED effect.
void menu_enter(void);
// Start the 67 animation independently of the display-dependent menu.
void menu_enter_67(uint64_t now_us);

void menu_update(unsigned int pressed_buttons, unsigned int held_buttons, uint64_t now_us);

// Draw the current menu screen into the OLED framebuffer.
void menu_draw(void);

// Changes whenever the menu screen needs redrawing.
uint32_t menu_revision(void);
