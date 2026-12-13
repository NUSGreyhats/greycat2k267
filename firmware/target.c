#include "common.h"
#include <stdarg.h>
#include <ctype.h>
#include "uart_tests.h"
#include "clock_diagnostics.h"
#include "pico/stdio_usb.h"
#include "oled.h"
#include "display.h"
#include "menu.h"
#include "audio.h"
#include "feedback.h"
#include "reader_tools.h"
#include "led_effects.h"
#include "name_store.h"

/*
 * TARGET application. MODE cycles through the named application modes.
 * In the UART lab, A repeats the current test and B selects the next test.
 * Game/debug output stays on USB so the UART waveform contains only the test.
 * The OLED is optional; the menu requires a connected display.
 */

typedef enum
{
    MODE_LED_PET = 0,
    MODE_REACTION,
    MODE_MEMORY,
    MODE_UART_LAB,
    MODE_MENU,
    MODE_NAME,
    MODE_IMAGE,
    MODE_COUNT
} BadgeMode;

typedef enum
{
    GAME_IDLE,
    REACTION_WAITING,
    REACTION_GO,
    MEMORY_SHOW_EYE,
    MEMORY_GAP,
    MEMORY_WAIT_FOR_INPUT,
    MEMORY_INPUT_FEEDBACK
} GameState;

#define BUTTON_A_MASK 1u
#define BUTTON_B_MASK 2u
#define BUTTON_MODE_MASK 4u
#define DEBOUNCE_US 25000u

// Only explicit commands received over UART get a UART response.
static bool reply_to_uart = false;
static bool name_prompt = false;

// Viewed from the button/component side with MODE at the top:
// bottom-left A = SW2/GP19; bottom-right B = SW6/GP20.
// The original D3/D4 order was opposite to these physical button sides.
// Keep game logic in A/B order and swap the physical outputs in one place.
static void set_eyes(bool eye_for_button_a, bool eye_for_button_b)
{
    leds(eye_for_button_b, eye_for_button_a);
}

// Deliberately public training data. This array is included in the flashed image.
const char lab_record[] __attribute__((used)) =
    "GREYCAT_LAB_V1\nowner=AYCEP\npet=GreyCat\n"
    "unlock=CATNIP-2026\nflag=AYCEP{external_flash_is_not_a_vault}\nEND_GREYCAT_LAB\n";
static void print_message(const char *format, ...)
{
    char text[384];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(text, sizeof text, format, arguments);
    va_end(arguments);
    if (reply_to_uart)
    {
        uart_puts(uart1, text);
    }
    else
    {
        printf("%s", text);
    }
}
static const char *const badge_mode_names[] = {"LED pet", "Reaction", "Memory", "UART lab", "Menu", "Name", "Image"};
static LedPetState pet_leds;
static uint64_t pattern_started_us;
static uint64_t memory_breath_cycle = UINT64_MAX;
static bool memory_breath_left;
static BadgeMode current_mode = MODE_NAME;
static GameState game_state = GAME_IDLE;
static uint best_reaction_ms = 99999;
static uint memory_sequence[32];
static uint sequence_length = 0;
static uint sequence_position = 0;
static uint32_t random_seed = 0x67cafe;
static uint64_t next_event_us = 0, reaction_started_us = 0;
// Display-only record of each game's last finished round.
static ViewNote reaction_note = NOTE_NONE, memory_note = NOTE_NONE;
static uint last_reaction_ms = 0, memory_score = 0;
static uint64_t unlocked_until_us = 0;
#define UNLOCKED_SCREEN_US 3000000u
// Timing seeds a game PRNG; this is not suitable for cryptographic secrets.
static uint32_t next_random_number(void)
{
    random_seed ^= (uint32_t)time_us_64();
    random_seed ^= random_seed << 13;
    random_seed ^= random_seed >> 17;
    random_seed ^= random_seed << 5;
    return random_seed;
}
// USB-only status gives the facilitator settings without putting hints on TX.
static void print_usb_status(void)
{
    printf("Application: %s\r\n", badge_mode_names[current_mode]);
    printf("OLED: %s\r\n", oled_present() ? "found" : "not found");
    printf("Name: %s\r\n", badge_name_get());
    printf("Name font: %s\r\n", badge_font_get() == FONT_LARGE ? "large" :
           badge_font_get() == FONT_SMALL ? "small" : "auto");
    printf("Audio: %s\r\n", audio_is_playing() ? "playing" : "idle");
    if (current_mode == MODE_UART_LAB)
    {
        const UartTest *test = uart_test_current();
        printf("UART test %u/%u: %s; %lu baud, %u%c%u; TX=GP4, RX=GP5.\r\n",
               uart_test_current_index() + 1, uart_test_count(), test->name,
               (unsigned long)test->baud_rate, test->data_bits, test->parity, test->stop_bits);
        printf("A repeats; B changes test; MODE changes application.\r\n");
    }
    else if (current_mode == MODE_MENU)
    {
        printf("Menu: A next item; B select. Pong: hold A/B, A+B quits.\r\n");
    }
}

// Console text stays on USB; the UART lab signal contains only its exercise.
static void print_usb_controls(void)
{
    printf("\r\nCurrent controls:\r\n");
    switch (current_mode)
    {
    case MODE_LED_PET:
        printf("  Press A/B: light each eye    Hold 1s: toggle its latch\r\n"
               "  A+B: meow\r\n");
        break;
    case MODE_UART_LAB:
        printf("  A: repeat UART test    B: select next test\r\n");
        break;
    case MODE_REACTION:
        printf("  A: start/retry    B: react when BOTH eyes light\r\n");
        break;
    case MODE_MEMORY:
        printf("  A: start/retry    Then repeat flashes: A=left, B=right\r\n");
        break;
    case MODE_MENU:
        printf("  A: next item    B: select\r\n"
               "  Pong: A down, B up; hold A+B to leave. B leaves Image/results.\r\n");
        break;
    case MODE_NAME:
        printf("  B: open menu when OLED is connected\r\n");
        break;
    case MODE_IMAGE:
        printf("  B: return to menu, or Name without OLED\r\n");
        break;
    default:
        break;
    }
    printf("  MODE: switch application\r\n");
}

static void print_usb_help(void)
{
    printf("\r\n=== GreyCat Help ===\r\n"
           "\r\nSOUND\r\n"
           "  meow             Play the cat meow\r\n"
           "  say              Speak \"Hello. I am Grey Cat.\"\r\n"
           "  say <text>       Speak a short English phrase\r\n"
           "                   Up to 80 characters and 4 seconds.\r\n"
           "                   Use letters, spaces and . , ! ? ' -\r\n"
           "                   One sound at a time; no playback queue.\r\n"
           "\r\nBADGE\r\n"
           "  status           Show current mode, OLED and audio state\r\n"
           "  name             Change the saved badge name\r\n"
           "  fontsize [size]  Name font: auto, small, or large\r\n"
           "  info             Show badge and training-record information\r\n"
           "  mode             Switch to the next application\r\n"
           "  mode <name>      Select pet, reaction, memory, uart, image, menu, or name\r\n"
           "  reset            Reset the game state (does not reboot)\r\n"
           "  help             Show this help\r\n"
           "  echo on|off      Show/hide typed USB commands (default on)\r\n"
           "\r\nREADER TOOLS\r\n"
           "  bridge           Use this USB port as a UART adapter\r\n"
           "                   GP4 = TX, GP5 = RX; connect a common ground.\r\n"
           "                   Terminal settings control UART baud/framing.\r\n"
           "                   Ctrl-] or MODE returns to this console.\r\n"
           "  reader           Open the external flash-reader console\r\n"
           "                   Use uppercase HELP there for reader commands.\r\n"
           "                   EXIT or MODE returns to this console.\r\n"
           "\r\nUART LAB\r\n"
           "  next             Select the next UART test\r\n"
           "  repeat           Transmit the current test again\r\n"
           "                   These commands work in UART lab mode.\r\n"
           "\r\nSTORAGE CHALLENGE\r\n"
           "  hint             Show a hint for the flash-storage challenge\r\n"
           "  unlock <word>    Submit the recovered training value\r\n"
           "\r\nDIAGNOSTICS\r\n"
           "  oled             Check the display, I2C bus and frame counters\r\n"
           "  oled <hz>        Request a different OLED I2C bus speed\r\n"
           "  clocks           Show clock and flash-interface diagnostics\r\n"
           "\r\nSend commands with Enter.\r\n");
}

static void print_startup_message(void)
{
    printf("\r\n=== " VERSION " | BADGE + READER ===\r\n"
           "\r\nMode: %s\r\nOLED: %s    Audio: %s\r\n"
           "\r\nTry your cat:\r\n"
           "  meow             Play a cat meow\r\n"
           "  say hello        Speak a short English phrase\r\n"
           "  mode             Switch to the next application\r\n"
           "\r\nTools:\r\n"
           "  bridge           USB <-> UART adapter (GP4 TX / GP5 RX)\r\n"
           "  reader           External flash-reader console\r\n",
           badge_mode_names[current_mode], oled_present() ? "connected" : "not found",
           audio_is_playing() ? "playing" : "idle");
    print_usb_controls();
    printf("\r\nType help for all commands.\r\n"
           "Send commands with Enter / a newline.\r\n"
           "Input echo is on; turn off local echo in your terminal.\r\n> ");
}

static void select_mode(BadgeMode mode)
{
    if (mode == MODE_MENU && !oled_present())
    {
        print_message("Menu requires a connected OLED.\r\n");
        return;
    }
    current_mode = mode;
    if (mode == MODE_LED_PET)
        led_pet_enter(&pet_leds);
    game_state = GAME_IDLE;
    set_eyes(false, false);
    uart_tx_wait_blocking(uart1);
    if (current_mode == MODE_UART_LAB)
    {
        uart_test_select(uart_test_current_index());
    }
    else
    {
        uart_set_baudrate(uart1, 115200);
        uart_set_format(uart1, 8, 1, UART_PARITY_NONE);
    }
    reaction_note = memory_note = NOTE_NONE;
    memory_breath_cycle = UINT64_MAX;
    if (current_mode == MODE_MENU)
        menu_enter();
    else if (current_mode == MODE_IMAGE)
        menu_enter_image(time_us_64());
    pattern_started_us = time_us_64();
    feedback_destination(mode == MODE_IMAGE ? FEEDBACK_IMAGE : (FeedbackDestination)mode);
    print_usb_status();
    print_usb_controls();
}

static void select_next_mode(void)
{
    BadgeMode next;
    if (current_mode == MODE_UART_LAB)
        next = MODE_IMAGE;
    else if (current_mode == MODE_IMAGE)
        next = oled_present() ? MODE_MENU : MODE_NAME;
    else if (current_mode == MODE_MENU || current_mode == MODE_NAME)
        next = current_mode == MODE_MENU ? MODE_NAME : MODE_LED_PET;
    else
        next = (BadgeMode)(current_mode + 1);
    select_mode(next);
}

static bool parse_mode_name(const char *text, BadgeMode *mode)
{
    static const char *const names[] = {"pet", "reaction", "memory", "uart", "menu", "name", "image"};
    while (*text == ' ')
        ++text;
    size_t length = strlen(text);
    while (length && text[length - 1] == ' ')
        --length;
    char name[24];
    if (!length || length >= sizeof name)
        return false;
    for (size_t i = 0; i < length; ++i)
        name[i] = (char)tolower((unsigned char)text[i]);
    name[length] = 0;
    if (!strcmp(name, "led pet"))
        strcpy(name, "pet");
    else if (!strcmp(name, "uart lab"))
        strcpy(name, "uart");
    for (uint i = 0; i < MODE_COUNT; ++i)
        if (!strcmp(name, names[i]))
        {
            *mode = (BadgeMode)i;
            return true;
        }
    return false;
}
static void enter_reader_tool(bool bridge)
{
    game_state = GAME_IDLE;
    reaction_note = memory_note = NOTE_NONE;
    feedback_suspend();
    reader_tools_enter(bridge ? READER_BRIDGE : READER_COMMAND);
    printf(bridge ? "OK BRIDGE; Ctrl-] or MODE exits\r\n" : "OK READER\r\n");
    stdio_flush();
}

// Commands are collected separately for USB and UART, then dispatched here.
static void handle_console_command(char *text)
{
    if (!reply_to_uart && name_prompt)
    {
        name_prompt = false;
        NameResult result = badge_name_set(text);
        if (result == NAME_INVALID)
            printf("Use 1-16 printable characters.\r\n");
        else {
            display_name_changed();
            printf(result == NAME_SAVED ? "Name saved: %s\r\n" :
                   "Name set until reset (storage unavailable): %s\r\n", badge_name_get());
        }
    }
    else if (!reply_to_uart && !strcmp(text, "name"))
    {
        name_prompt = true;
        printf("Enter new name (1-16 characters; blank cancels): ");
    }
    else if (!reply_to_uart && (!strcmp(text, "fontsize") || !strncmp(text, "fontsize ", 9)))
    {
        const char *arg = text[8] ? text + 9 : "";
        if (!*arg)
            printf("Name font: %s. Use fontsize auto, small, or large.\r\n",
                   badge_font_get() == FONT_LARGE ? "large" : badge_font_get() == FONT_SMALL ? "small" : "auto");
        else {
            NameFont font = !strcmp(arg, "small") ? FONT_SMALL : !strcmp(arg, "large") ? FONT_LARGE : FONT_AUTO;
            if (strcmp(arg, "auto") && strcmp(arg, "small") && strcmp(arg, "large"))
                printf("Use fontsize auto, small, or large.\r\n");
            else {
                NameResult result = badge_font_set(font);
                display_name_changed();
                printf(result == NAME_SAVED ? "Name font saved: %s\r\n" :
                       "Name font set until reset (storage unavailable): %s\r\n", arg);
            }
        }
    }
    else if (!reply_to_uart && (!strcmp(text, "echo on") || !strcmp(text, "echo off")))
    {
        reader_tools_set_echo(!strcmp(text, "echo on"));
        printf("Input echo %s.\r\n", reader_tools_echo_enabled() ? "on" : "off");
    }
    else if (!reply_to_uart && (!strcmp(text, "bridge") || !strcmp(text, "reader")))
        enter_reader_tool(!strcmp(text, "bridge"));
    else if (!strcmp(text, "help"))
    {
        if (!reply_to_uart)
            print_usb_help();
        else
            print_message("=== GreyCat UART Help ===\r\n"
                          "help           Show this help\r\n"
                          "info           Show badge information\r\n"
                          "hint           Show the storage challenge hint\r\n"
                          "unlock <word>  Submit the recovered training value\r\n"
                          "mode [name]    Next mode, or pet/reaction/memory/uart/image/menu/name\r\n"
                          "reset          Reset the game state\r\n");
    }
    else if (!reply_to_uart && !strcmp(text, "clocks"))
        print_clock_diagnostics();
    else if (!reply_to_uart && !strcmp(text, "oled"))
        oled_print_diagnostics();
    else if (!reply_to_uart && !strcmp(text, "meow"))
        printf(audio_play_meow() ? "Meow!\r\n" : "Audio busy or unavailable.\r\n");
    else if (!reply_to_uart && (!strcmp(text, "say") || !strncmp(text, "say ", 4)))
    {
        const char *phrase = text[3] ? text + 4 : "Hello. I am Grey Cat.";
        uint64_t started = time_us_64();
        AudioSpeechResult result = audio_say(phrase);
        if (result == AUDIO_SPEECH_OK)
            printf("Speaking: %s (rendered in %lu ms)\r\n", phrase,
                   (unsigned long)((time_us_64() - started) / 1000));
        else if (result == AUDIO_SPEECH_BUSY)
            printf("Audio busy.\r\n");
        else if (result == AUDIO_SPEECH_UNAVAILABLE)
            printf("Audio unavailable.\r\n");
        else
            printf("Use a short English phrase: letters, spaces, . , ! ? ' -; "
                   "max 80 characters and 4 seconds of speech.\r\n");
    }
    else if (!reply_to_uart && !strncmp(text, "oled ", 5))
    {
        oled_set_bus_speed((uint32_t)strtoul(text + 5, NULL, 10));
        printf("OLED I2C speed request %s Hz; counters reset.\r\n", text + 5);
    }
    else if (!reply_to_uart && !strcmp(text, "status"))
        print_usb_status();
    else if (!reply_to_uart && current_mode == MODE_UART_LAB && !strcmp(text, "next"))
    {
        uart_test_select(uart_test_current_index() + 1);
        pattern_started_us = time_us_64();
        print_usb_status();
    }
    else if (!reply_to_uart && current_mode == MODE_UART_LAB && !strcmp(text, "repeat"))
        uart_test_transmit();
    else if (!strcmp(text, "info"))
        print_message("RP2350 GreyCat; 2 LEDs; 3 buttons; external SPI NOR; OLED %s.\r\nLab record "
                      "marker: GREYCAT_LAB_V1 (%c).\r\n",
                      oled_present() ? "found" : "not found", *(volatile const char *)lab_record);
    else if (!strcmp(text, "hint"))
        print_message("Power-off storage can reveal what the console hides. Search the raw flash "
                      "dump for GREYCAT_LAB_V1; find unlock=.\r\n");
    else if (!strncmp(text, "unlock ", 7))
    {
        // Compare against the value in the record, instead of a second copy in code.
        const char *stored_key = strstr(lab_record, "unlock=") + 7;
        size_t key_length = strcspn(stored_key, "\n");
        if (strlen(text + 7) == key_length && !memcmp(text + 7, stored_key, key_length))
        {
            print_message("Unlocked! You recovered the training value from storage.\r\n");
            set_eyes(true, true);
            unlocked_until_us = time_us_64() + UNLOCKED_SCREEN_US;
        }
        else
            print_message("Incorrect training value. Try hint.\r\n");
    }
    else if (!strcmp(text, "mode"))
        select_next_mode();
    else if (!strncmp(text, "mode ", 5))
    {
        BadgeMode mode;
        if (parse_mode_name(text + 5, &mode))
            select_mode(mode);
        else
            print_message("Usage: mode <pet|reaction|memory|uart|image|menu|name>. "
                          "Bare mode selects the next application.\r\n");
    }
    else if (!strcmp(text, "reset"))
    {
        game_state = GAME_IDLE;
        reaction_note = memory_note = NOTE_NONE;
        set_eyes(false, false);
        print_message("Game state reset.\r\n");
        if (!reply_to_uart)
            print_usb_controls();
    }
    else
        print_message("Unknown command. Try help.\r\n");
}
// Each mode has its own update function; no game loop blocks button polling.
static void update_uart_lab(uint pressed_buttons, uint64_t now_us)
{
    if (pressed_buttons & BUTTON_B_MASK)
    {
        uart_test_select(uart_test_current_index() + 1);
        pattern_started_us = now_us;
        print_usb_status();
    }
    else if (pressed_buttons & BUTTON_A_MASK)
    {
        uart_test_transmit();
    }
    uart_test_update(now_us);
    set_eyes(true, true);
    return;
}

static void update_led_pet(uint pressed_buttons, uint held_buttons, uint64_t now_us)
{
    // Squeeze both paws: the second press while the other is held meows.
    if ((held_buttons & 3) == 3 && (pressed_buttons & 3))
        audio_play_meow();
    led_pet_update(&pet_leds, (uint8_t)held_buttons, now_us);
    uint8_t output = led_pet_output(&pet_leds, (uint8_t)held_buttons);
    set_eyes(output & 1u, output & 2u);
    return;
}

static void update_reaction_game(uint pressed_buttons, uint64_t now_us)
{
    if (game_state == GAME_IDLE && (pressed_buttons & 1))
    {
        set_eyes(false, false);
        next_event_us = now_us + 1500000 + next_random_number() % 2500000;
        game_state = REACTION_WAITING;
        reaction_note = NOTE_NONE;
        print_message("Wait for both eyes...\r\n");
    }
    if (game_state == REACTION_WAITING && (pressed_buttons & 2))
    {
        game_state = GAME_IDLE;
        reaction_note = NOTE_TOO_EARLY;
        print_message("Too early! A to retry.\r\n");
    }
    if (game_state == REACTION_WAITING && now_us >= next_event_us)
    {
        set_eyes(true, true);
        reaction_started_us = now_us;
        game_state = REACTION_GO;
    }
    else if (game_state == REACTION_GO && (pressed_buttons & 2))
    {
        uint reaction_ms = (now_us - reaction_started_us) / 1000;
        if (reaction_ms < best_reaction_ms)
            best_reaction_ms = reaction_ms;
        print_message("Reaction %u ms; best %u ms. A to retry.\r\n", reaction_ms, best_reaction_ms);
        game_state = GAME_IDLE;
        last_reaction_ms = reaction_ms;
        reaction_note = NOTE_RESULT;
        set_eyes(false, false);
    }
    else if (game_state == REACTION_GO && now_us - reaction_started_us > 10000000)
    {
        game_state = GAME_IDLE;
        reaction_note = NOTE_TIMED_OUT;
        set_eyes(false, false);
        print_message("Timed out. A to retry.\r\n");
    }
    return;
}

static void update_memory_game(uint pressed_buttons, uint64_t now_us)
{
    if (game_state == GAME_IDLE && (pressed_buttons & 1))
    {
        set_eyes(false, false);
        sequence_length = 1;
        memory_sequence[0] = next_random_number() & 1;
        sequence_position = 0;
        game_state = MEMORY_SHOW_EYE;
        memory_note = NOTE_NONE;
        next_event_us = now_us + 500000;
    }
    if (game_state == MEMORY_SHOW_EYE && now_us >= next_event_us)
    {
        set_eyes(memory_sequence[sequence_position] == 0, memory_sequence[sequence_position] == 1);
        next_event_us = now_us + 450000;
        game_state = MEMORY_GAP;
    }
    else if (game_state == MEMORY_GAP && now_us >= next_event_us)
    {
        set_eyes(false, false);
        next_event_us = now_us + 250000;
        if (++sequence_position == sequence_length)
        {
            game_state = MEMORY_WAIT_FOR_INPUT;
            sequence_position = 0;
            print_message("Repeat %u flashes.\r\n", sequence_length);
        }
        else
            game_state = MEMORY_SHOW_EYE;
    }
    else if (game_state == MEMORY_WAIT_FOR_INPUT && (pressed_buttons & 3))
    {
        if ((pressed_buttons & 3) == 3 ||
            ((pressed_buttons & 2) ? 1u : 0u) != memory_sequence[sequence_position])
        {
            print_message("Wrong eye. Score %u. A to restart.\r\n", sequence_length - 1);
            memory_score = sequence_length - 1;
            memory_note = NOTE_WRONG;
            game_state = GAME_IDLE;
            set_eyes(false, false);
        }
        else
        {
            set_eyes(pressed_buttons & 1, pressed_buttons & 2);
            next_event_us = now_us + 200000;
            game_state = MEMORY_INPUT_FEEDBACK;
        }
    }
    else if (game_state == MEMORY_INPUT_FEEDBACK && now_us >= next_event_us)
    {
        set_eyes(false, false);
        if (++sequence_position == sequence_length)
        {
            if (sequence_length == 32)
            {
                print_message("Perfect! 32 rounds completed.\r\n");
                memory_note = NOTE_PERFECT;
                game_state = GAME_IDLE;
            }
            else
            {
                memory_sequence[sequence_length++] = next_random_number() & 1;
                sequence_position = 0;
                game_state = MEMORY_SHOW_EYE;
                next_event_us = now_us + 700000;
            }
        }
        else
            game_state = MEMORY_WAIT_FOR_INPUT;
    }
}

static FeedbackDestination menu_feedback_destination(MenuEvent event)
{
    switch (event)
    {
    case MENU_EVENT_NAME: return FEEDBACK_NAME;
    case MENU_EVENT_PONG: return FEEDBACK_PONG;
    case MENU_EVENT_IMAGE: return FEEDBACK_IMAGE;
    default: return FEEDBACK_MENU;
    }
}

static void update_current_mode(uint pressed_buttons, uint held_buttons, uint64_t now_us)
{
    if (pressed_buttons & BUTTON_MODE_MASK)
    {
        select_next_mode();
        return;
    }
    switch (current_mode)
    {
    case MODE_UART_LAB:
        update_uart_lab(pressed_buttons, now_us);
        break;
    case MODE_LED_PET:
        update_led_pet(pressed_buttons, held_buttons, now_us);
        break;
    case MODE_REACTION:
        update_reaction_game(pressed_buttons, now_us);
        if (game_state == GAME_IDLE)
        {
            uint8_t pattern = led_reaction_pattern(now_us >= pattern_started_us ? now_us - pattern_started_us : 0);
            set_eyes(pattern & 1u, pattern & 2u);
        }
        break;
    case MODE_MEMORY:
        update_memory_game(pressed_buttons, now_us);
        if (game_state == GAME_IDLE)
        {
            uint64_t elapsed = now_us >= pattern_started_us ? now_us - pattern_started_us : 0;
            uint64_t cycle = elapsed / 2000000;
            if (cycle != memory_breath_cycle)
            {
                memory_breath_cycle = cycle;
                memory_breath_left = (next_random_number() & 1u) != 0;
            }
            uint8_t level = led_breath_level(elapsed);
            led_brightness(LED_B, memory_breath_left ? level : 0);
            led_brightness(LED_A, memory_breath_left ? 0 : level);
        }
        else
            memory_breath_cycle = UINT64_MAX;
        break;
    case MODE_MENU:
    {
        if (!oled_present())
        {
            select_mode(MODE_NAME);
            break;
        }
        menu_update(pressed_buttons, held_buttons, now_us);
        MenuAction action = menu_take_action();
        switch (action)
        {
        case MENU_ACTION_PET: select_mode(MODE_LED_PET); break;
        case MENU_ACTION_UART: select_mode(MODE_UART_LAB); break;
        case MENU_ACTION_REACTION: select_mode(MODE_REACTION); break;
        case MENU_ACTION_MEMORY: select_mode(MODE_MEMORY); break;
        case MENU_ACTION_NAME: select_mode(MODE_NAME); break;
        case MENU_ACTION_IMAGE: select_mode(MODE_IMAGE); break;
        default: break;
        }
        MenuEvent event = menu_take_event();
        if (event == MENU_EVENT_PORTRAIT || event == MENU_EVENT_LANDSCAPE)
            feedback_announce(event == MENU_EVENT_PORTRAIT ? FEEDBACK_PORTRAIT : FEEDBACK_LANDSCAPE);
        else if (event != MENU_EVENT_NONE)
            feedback_destination(menu_feedback_destination(event));
        if (action != MENU_ACTION_NONE)
            printf("> ");
        break;
    }
    case MODE_IMAGE:
        if (pressed_buttons & BUTTON_B_MASK)
            select_mode(oled_present() ? MODE_MENU : MODE_NAME);
        else
            menu_update(0, held_buttons, now_us);
        break;
    case MODE_NAME:
    {
        if ((pressed_buttons & BUTTON_B_MASK) && oled_present())
        {
            select_mode(MODE_MENU);
            break;
        }
        uint8_t level = led_breath_level(now_us >= pattern_started_us ? now_us - pattern_started_us : 0);
        led_brightness(LED_A, level);
        led_brightness(LED_B, level);
        break;
    }
    default:
        break;
    }
}

_Static_assert(MODE_LED_PET == (int)VIEW_PET && MODE_UART_LAB == (int)VIEW_UART_LAB &&
                   MODE_REACTION == (int)VIEW_REACTION && MODE_MEMORY == (int)VIEW_MEMORY &&
                   MODE_MENU == (int)VIEW_MENU && MODE_NAME == (int)VIEW_NAME &&
                   MODE_IMAGE == (int)VIEW_IMAGE,
               "BadgeMode and ViewMode must list modes in the same order");
_Static_assert(MODE_NAME == (int)FEEDBACK_NAME && MODE_MENU == (int)FEEDBACK_MENU,
               "BadgeMode and feedback destinations must list modes in the same order");

// Snapshot the state the OLED shows. Zero the whole struct first: the display
// compares views with memcmp, which also compares padding bytes.
static void fill_display_view(DisplayView *view, uint64_t now_us)
{
    memset(view, 0, sizeof *view);
    view->mode = (uint8_t)current_mode; // BadgeMode and ViewMode share an order
    view->unlocked = now_us < unlocked_until_us;
    // set_eyes() swaps the physical LEDs, so read them back in A/B order here.
    view->eye_a = gpio_get_out_level(LED_B);
    view->eye_b = gpio_get_out_level(LED_A);
    view->uart_test = (uint8_t)uart_test_current_index();
    view->uart_test_count = (uint8_t)uart_test_count();
    switch (game_state)
    {
    case REACTION_WAITING:
        view->phase = PHASE_WAITING;
        break;
    case REACTION_GO:
        view->phase = PHASE_GO;
        break;
    case MEMORY_SHOW_EYE:
    case MEMORY_GAP:
        view->phase = PHASE_WATCH;
        break;
    case MEMORY_WAIT_FOR_INPUT:
    case MEMORY_INPUT_FEEDBACK:
        view->phase = PHASE_YOUR_TURN;
        break;
    default:
        view->phase = PHASE_IDLE;
        break;
    }
    if (current_mode == MODE_REACTION)
    {
        view->note = (uint8_t)reaction_note;
        view->last_ms = last_reaction_ms;
        view->best_ms = best_reaction_ms == 99999 ? 0 : best_reaction_ms;
    }
    else if (current_mode == MODE_MEMORY)
    {
        view->note = (uint8_t)memory_note;
        view->memory_position = (uint8_t)sequence_position;
        view->memory_length = (uint8_t)sequence_length;
        view->memory_score = (uint8_t)memory_score;
    }
    else if (current_mode == MODE_MENU || current_mode == MODE_IMAGE)
    {
        view->menu_revision = menu_revision();
    }
}

// Tools suspend application input and UART generation, while the OLED worker
// and DMA audio completion checks continue normally.
static void restore_badge_uart(void)
{
    reader_tools_leave();
    uart_init(uart1, 115200);
    gpio_set_function(4, GPIO_FUNC_UART);
    gpio_set_function(5, GPIO_FUNC_UART);
    uart_set_hw_flow(uart1, false, false);
    uart_set_format(uart1, 8, 1, UART_PARITY_NONE);
    if (current_mode == MODE_UART_LAB)
        uart_test_select(uart_test_current_index());
    feedback_destination(current_mode == MODE_MENU ?
        menu_feedback_destination(menu_destination()) :
        current_mode == MODE_IMAGE ? FEEDBACK_IMAGE : (FeedbackDestination)current_mode);
    printf("OK CONSOLE\r\n> ");
}

int main(void)
{
    board_init();
    badge_name_init();
    reader_tools_init();
    bool wait_button_release = !gpio_get(BUTTON_A) || !gpio_get(BUTTON_B) || !gpio_get(BUTTON_MODE);
    oled_init();
    oled_wait_for_initial_probe(500);
    pattern_started_us = time_us_64();
    feedback_init((FeedbackDestination)current_mode); // Startup meow only, no speech.
    display_init(time_us_64());
    audio_play_meow();
    sleep_ms(300);
    bool usb_was_connected = false;
    char command_lines[2][96] = {{0}};
    uint command_lengths[2] = {0};
    bool command_overflow[2] = {0};
    uint stable_buttons = 0, previous_raw_buttons = 0;
    uint64_t last_button_change_us = 0, next_tool_display_us = 0;
    int console_paired_ending = 0;
    while (true)
    {
        audio_update();
        ReaderStatus tools = reader_tools_status();
        bool usb_is_connected = stdio_usb_connected();
        if (!usb_is_connected)
        {
            reader_tools_set_echo(true);
            name_prompt = false;
            console_paired_ending = 0;
            command_lengths[0] = 0;
            command_overflow[0] = false;
        }
        if (usb_is_connected && !usb_was_connected && tools.state == READER_OFF)
            print_startup_message();
        usb_was_connected = usb_is_connected;
        uint64_t now_us = time_us_64();
        uint raw_buttons = (!gpio_get(BUTTON_A)) | ((!gpio_get(BUTTON_B)) << 1) |
                           ((!gpio_get(BUTTON_MODE)) << 2);
        if (raw_buttons != previous_raw_buttons)
        {
            previous_raw_buttons = raw_buttons;
            last_button_change_us = now_us;
        }
        uint pressed_buttons = 0;
        if (wait_button_release)
        {
            if (!raw_buttons && now_us - last_button_change_us >= DEBOUNCE_US)
            {
                wait_button_release = false;
                stable_buttons = 0;
            }
        }
        else if (raw_buttons != stable_buttons && now_us - last_button_change_us >= DEBOUNCE_US)
        {
            pressed_buttons = raw_buttons & ~stable_buttons;
            stable_buttons = raw_buttons;
        }
        if (tools.state != READER_OFF)
        {
            bool exit = (pressed_buttons & BUTTON_MODE_MASK) != 0;
            if (exit || reader_tools_poll())
            {
                restore_badge_uart();
                memset(command_lengths, 0, sizeof command_lengths);
                memset(command_overflow, 0, sizeof command_overflow);
                next_tool_display_us = 0;
                console_paired_ending = 0;
            }
        }
        else
        {
            for (uint channel = 0; channel < 2; channel++)
            {
                int ch = channel ? (uart_is_readable(uart1) ? uart_getc(uart1) : -1) :
                                   getchar_timeout_us(0);
                if (ch < 0)
                    continue;
                if (!channel && console_paired_ending)
                {
                    int expected = console_paired_ending;
                    console_paired_ending = 0;
                    if (ch == expected)
                        continue;
                }
                if (ch == 0x1d && !channel)
                {
                    if (command_lengths[0])
                        printf("\r\n> ");
                    command_lengths[0] = 0;
                    command_overflow[0] = false;
                }
                else if (ch == '\r' || ch == '\n')
                {
                    if (!channel)
                    {
                        if (reader_tools_echo_enabled())
                            printf("\r\n");
                        console_paired_ending = ch == '\r' ? '\n' : '\r';
                    }
                    if (command_overflow[channel])
                        print_message("Command too long.\r\n");
                    else if (!channel && name_prompt && !command_lengths[channel])
                    {
                        name_prompt = false;
                        printf("Name change cancelled.\r\n");
                    }
                    else if (command_lengths[channel])
                    {
                        command_lines[channel][command_lengths[channel]] = 0;
                        reply_to_uart = channel == 1;
                        handle_console_command(command_lines[channel]);
                        if (!channel)
                            reader_tools_command_ending(ch);
                        reply_to_uart = false;
                    }
                    command_lengths[channel] = 0;
                    command_overflow[channel] = false;
                    if (!channel && reader_tools_status().state != READER_BRIDGE && !name_prompt)
                        printf("> ");
                }
                else if (ch == 8 || ch == 127)
                {
                    if (command_lengths[channel])
                    {
                        command_lengths[channel]--;
                        if (!channel && reader_tools_echo_enabled())
                            printf("\b \b");
                    }
                }
                else if (ch >= 32 && ch < 127)
                {
                    if (command_lengths[channel] < 95)
                    {
                        command_lines[channel][command_lengths[channel]++] = (char)ch;
                        if (!channel && reader_tools_echo_enabled())
                            printf("%c", ch);
                    }
                    else
                        command_overflow[channel] = true;
                }
                if (reader_tools_status().state != READER_OFF)
                {
                    memset(command_lengths, 0, sizeof command_lengths);
                    memset(command_overflow, 0, sizeof command_overflow);
                    next_tool_display_us = 0;
                    console_paired_ending = 0;
                    break;
                }
            }
            if (reader_tools_status().state == READER_OFF)
                update_current_mode(pressed_buttons, stable_buttons, now_us);
        }
        tools = reader_tools_status();
        if (tools.state == READER_OFF || now_us >= next_tool_display_us)
        {
            DisplayView view;
            fill_display_view(&view, now_us);
            view.tool_state = (uint8_t)tools.state;
            view.tool_armed = tools.armed;
            view.tool_reading = tools.reading;
            view.tool_progress = tools.progress;
            view.tool_supported = tools.supported;
            view.tool_auto = tools.automatic;
            view.tool_baud = tools.baud;
            view.tool_bits = tools.data_bits;
            view.tool_stops = tools.stop_bits;
            view.tool_parity = tools.parity;
            view.tool_errors = tools.receive_errors;
            view.tool_overruns = tools.rx_overruns + tools.tx_overruns;
            display_update(&view, now_us);
            next_tool_display_us = now_us + 100000;
        }
        bool active_game = (current_mode == MODE_REACTION || current_mode == MODE_MEMORY) &&
                           game_state != GAME_IDLE;
        feedback_update((uint8_t)pressed_buttons, tools.state == READER_OFF && !active_game);
        if (tools.state == READER_OFF)
            sleep_ms(1);
        else
            tight_loop_contents();
    }
}
