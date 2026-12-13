/*
 * Per-mode OLED screens for TARGET. Layouts fit both the 64-pixel-wide
 * portrait canvas (8 characters per line) and the 64-pixel-tall landscape
 * canvas (a title plus four lines).
 */
#include <stdio.h>
#include <string.h>

#include "oled.h"
#include "menu.h"
#include "display.h"
#include "reader_tools.h"
#include "name_store.h"

#define SPLASH_US 1500000u

static DisplayView last_view;
static bool last_view_valid = false;
static bool last_portrait = true;
static uint64_t splash_until_us = 0;
static bool splash_drawn = false;

static void title(const char *text)
{
    oled_text(text, 0, 0);
    oled_hline(0, 10, oled_width(), true);
}

// Body lines 0..3 sit at y = 16, 28, 40, 52.
static void line(int number, const char *text)
{
    oled_text(text, 0, 16 + 12 * number);
}

void display_draw_name(void)
{
    const char *name = badge_name_get();
    NameFont font = badge_font_get();
    if (font == FONT_AUTO && !strcmp(name, "GreyCat"))
    {
        if (oled_is_portrait()) {
            oled_text("Hello", 0, 8);
            oled_text("I'm", 0, 20);
            oled_text_large("Grey", 0, 36);
            oled_text_large("Cat", 0, 55);
        } else {
            oled_text("Hello I'm", 0, 4);
            oled_text_large("GreyCat", 8, 24);
        }
        return;
    }
    bool large = font == FONT_LARGE;
    oled_text("Hello", 0, 4);
    oled_text("I'm", 0, 16);
    unsigned width = (unsigned)oled_width() / (large ? 16u : 8u);
    unsigned height = large ? 18u : 12u;
    char row[BADGE_NAME_MAX + 1];
    size_t length = strlen(name);
    for (unsigned offset = 0, line_no = 0; offset < length; offset += width, ++line_no) {
        unsigned count = (unsigned)(length - offset);
        if (count > width) count = width;
        memcpy(row, name + offset, count);
        row[count] = 0;
        if (large) oled_text_large(row, 0, 28 + (int)(line_no * height));
        else oled_text(row, 0, 28 + (int)(line_no * height));
    }
}

static void draw_eye(int centre_x, bool lit, const char *label)
{
    const int size = 14, top = 20;
    if (lit)
        oled_fill_rect(centre_x - size / 2, top, size, size, true);
    else
        oled_rect(centre_x - size / 2, top, size, size, true);
    oled_text(label, centre_x - 4, top + size + 4);
}

static void draw_pet(const DisplayView *view)
{
    int width = oled_width();
    title("PET");
    draw_eye(width / 4, view->eye_a, "A");
    draw_eye(3 * width / 4, view->eye_b, "B");
    line(3, "1s:latch");
}

static void draw_uart_lab(const DisplayView *view)
{
    char text[16];
    title("UART LAB");
    // Test number only: settings and messages are the exercise's answers.
    snprintf(text, sizeof text, "Test %u/%u", view->uart_test + 1u, view->uart_test_count);
    line(0, text);
    line(1, "A:repeat");
    line(2, "B:next");
}

static void draw_reaction(const DisplayView *view)
{
    char text[16];
    title("REACTION");
    if (view->phase == PHASE_WAITING)
    {
        line(0, "Wait...");
        line(1, "for both");
        line(2, "eyes");
    }
    else if (view->phase == PHASE_GO)
    {
        oled_text_large("GO!", 0, 16);
        line(2, "Press B");
    }
    else
    {
        switch (view->note)
        {
        case NOTE_TOO_EARLY:
            line(0, "Too");
            line(1, "early!");
            line(2, "A: retry");
            break;
        case NOTE_RESULT:
            snprintf(text, sizeof text, "%lu ms", (unsigned long)view->last_ms);
            line(0, text);
            line(2, "A: retry");
            break;
        case NOTE_TIMED_OUT:
            line(0, "Timed");
            line(1, "out");
            line(2, "A: retry");
            break;
        default:
            line(0, "A: start");
            break;
        }
    }
    if (view->best_ms)
    {
        snprintf(text, sizeof text, "Best %lu", (unsigned long)view->best_ms);
        line(3, text);
    }
}

static void draw_memory(const DisplayView *view)
{
    char text[16];
    title("MEMORY");
    if (view->phase == PHASE_WATCH)
    {
        line(0, "Watch");
        snprintf(text, sizeof text, "Round %u", view->memory_length);
        line(1, text);
    }
    else if (view->phase == PHASE_YOUR_TURN)
    {
        line(0, "Repeat");
        snprintf(text, sizeof text, "%u/%u", view->memory_position, view->memory_length);
        line(1, text);
        line(2, "A=L B=R");
    }
    else if (view->note == NOTE_WRONG)
    {
        line(0, "Wrong!");
        snprintf(text, sizeof text, "Score %u", view->memory_score);
        line(1, text);
        line(2, "A: again");
    }
    else if (view->note == NOTE_PERFECT)
    {
        line(0, "Perfect!");
        line(1, "32/32");
        line(2, "A: again");
    }
    else
    {
        line(0, "A: start");
    }
}

static void draw_unlocked(void)
{
    oled_rect(0, 0, oled_width(), oled_height(), true);
    oled_text("UNLOCKED", 0, 4);
    oled_hline(0, 14, oled_width(), true);
    line(1, "Found it");
    line(2, "in flash");
}

void display_init(uint64_t now_us)
{
    splash_until_us = now_us + SPLASH_US;
    splash_drawn = false;
    last_view_valid = false;
}

void display_name_changed(void)
{
    last_view_valid = false;
    splash_drawn = false;
}

void display_update(const DisplayView *view, uint64_t now_us)
{
    if (!view->tool_state && now_us < splash_until_us)
    {
        if (!splash_drawn)
        {
            oled_clear();
            display_draw_name();
            oled_request_frame();
            splash_drawn = true;
        }
        return;
    }
    // target.c zeroes the whole struct, so memcmp also covers padding.
    if (last_view_valid && last_portrait == oled_is_portrait() &&
        !memcmp(view, &last_view, sizeof *view))
        return;
    last_view = *view;
    last_view_valid = true;
    last_portrait = oled_is_portrait();

    oled_clear();
    if (view->tool_state)
    {
        char text[24];
        title(view->tool_state == READER_BRIDGE ? "USB UART" : "Flash");
        if (view->tool_state == READER_BRIDGE)
        {
            snprintf(text, sizeof text, "%lu", (unsigned long)view->tool_baud);
            line(0, text);
            snprintf(text, sizeof text, "%u%c%u %s", view->tool_bits,
                     view->tool_parity, view->tool_stops, view->tool_auto ? "AUTO" : "MAN");
            line(1, text);
            snprintf(text, sizeof text, "E%lu O%lu", (unsigned long)view->tool_errors,
                     (unsigned long)view->tool_overruns);
            line(2, view->tool_supported ? text : "Bad fmt");
        }
        else
        {
            line(0, view->tool_armed ? "ARMED" : "Released");
            snprintf(text, sizeof text, "Read %u%%", view->tool_progress);
            line(1, view->tool_reading ? text : "USB cmds");
            line(2, "TX idle");
        }
        line(3, "MODE:out");
    }
    else if (view->unlocked)
        draw_unlocked();
    else
        switch (view->mode)
        {
        case VIEW_PET:
            draw_pet(view);
            break;
        case VIEW_UART_LAB:
            draw_uart_lab(view);
            break;
        case VIEW_REACTION:
            draw_reaction(view);
            break;
        case VIEW_MEMORY:
            draw_memory(view);
            break;
        case VIEW_MENU:
        case VIEW_IMAGE:
            menu_draw();
            break;
        case VIEW_NAME:
            display_draw_name();
            break;
        default:
            break;
        }
    oled_request_frame();
}
