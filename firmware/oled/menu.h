#pragma once

/*
 * Menu mode (the 5th MODE): the MicroPython demo's menu, ported to C.
 * Items: LED D3, LED D4, Pong, Rotate, Image.
 *
 * Buttons are bit masks: bit 0 = A (bottom-left, GP19), bit 1 = B (bottom-right,
 * GP20). MODE is handled by target.c and always leaves the menu.
 *   List:      A = next item, B = select.
 *   Pong:      hold A = paddle down, hold B = paddle up, hold A+B = back to menu.
 *   Game over: B = back to menu.        Image: B = back to menu.
 *
 * The menu works without an OLED: the LED items still toggle the eyes, and the
 * selected item and Pong scores are printed on TARGET USB.
 */
#include <stdbool.h>
#include <stdint.h>

// Call when MODE enters the menu. Restores the D3/D4 states chosen earlier.
void menu_enter(void);

void menu_update(unsigned int pressed_buttons, unsigned int held_buttons, uint64_t now_us);

// Draw the current menu screen into the OLED framebuffer.
void menu_draw(void);

// Changes whenever the menu screen needs redrawing.
uint32_t menu_revision(void);
