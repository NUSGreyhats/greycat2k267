#include "common.h"
#include <stdarg.h>
#include "uart_tests.h"
#include "clock_diagnostics.h"
#include "pico/stdio_usb.h"

/*
 * TARGET application. MODE cycles through four named application modes.
 * In the UART lab, A repeats the current test and B selects the next test.
 * Game/debug output stays on USB so the UART waveform contains only the test.
 */

typedef enum
{
    MODE_LED_PET = 0,
    MODE_UART_LAB,
    MODE_REACTION,
    MODE_MEMORY,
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
static BadgeMode current_mode = MODE_UART_LAB;
static GameState game_state = GAME_IDLE;
static uint best_reaction_ms = 99999;
static uint memory_sequence[32];
static uint sequence_length = 0;
static uint sequence_position = 0;
static uint32_t random_seed = 0x67cafe;
static uint64_t next_event_us = 0, reaction_started_us = 0;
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
    const char *names[] = {"LED pet", "UART lab", "Reaction", "Memory"};
    printf("Application: %s\r\n", names[current_mode]);
    if (current_mode == MODE_UART_LAB)
    {
        const UartTest *test = uart_test_current();
        printf("UART test %u/%u: %s; %lu baud, %u%c%u; TX=GP4, RX=GP5.\r\n",
               uart_test_current_index() + 1, uart_test_count(), test->name,
               (unsigned long)test->baud_rate, test->data_bits, test->parity, test->stop_bits);
        printf("A repeats; B changes test; MODE changes application.\r\n");
    }
}

// This banner is USB-only: never add hints to the participant UART signal.
static void print_usb_controls(void)
{
    printf("\r\nControls (button/component side, USB at the top):\r\n"
           "  Top = MODE. Bottom-left = A. Bottom-right = B.\r\n"
           "  MODE: 1 blink LED pet; 2 UART lab; 3 Reaction; 4 Memory.\r\n"
           "  UART lab: A repeats; B selects the next of 3 tests.\r\n"
           "  LED pet: hold A/B to light the matching eye.\r\n"
           "\r\nGames:\r\n"
           "  Reaction: A starts. Wait for BOTH eyes, then press B quickly.\r\n"
           "  Early B loses. A retries. Time and best time appear here.\r\n"
           "  Memory: A starts. Watch, then repeat with A=left, B=right.\r\n"
           "  Release between presses. Each round adds a flash, up to 32.\r\n"
           "  Wrong or simultaneous buttons end the game. A restarts.\r\n"
           "  Scores appear here on TARGET USB; MODE leaves a game.\r\n");
}

static void print_startup_message(void)
{
    printf("\r\n" VERSION " TARGET\r\n"
           "USB serial console: help, status, clocks, next, repeat.\r\n"
           "This is native USB CDC. Its baud/framing settings are ignored.\r\n"
           "The READER uses its USB settings to configure its physical UART.\r\n");
    print_usb_status();
    print_usb_controls();
}

static void select_next_mode(void)
{
    current_mode = (BadgeMode)((current_mode + 1) % MODE_COUNT);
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
    // One/two/three/four eye blinks identify pet/UART/reaction/memory.
    for (uint blink = 0; blink <= (uint)current_mode; blink++)
    {
        set_eyes(true, true);
        sleep_ms(90);
        set_eyes(false, false);
        sleep_ms(120);
    }
    print_usb_status();
    print_usb_controls();
}
// Commands are collected separately for USB and UART, then dispatched here.
static void handle_console_command(char *text)
{
    if (!strcmp(text, "help"))
    {
        print_message("help info hint unlock <word> mode reset\r\nMODE cycles: LED pet / UART lab "
                      "/ reaction / memory. USB: status clocks next repeat.\r\n");
        if (!reply_to_uart)
            print_usb_controls();
    }
    else if (!reply_to_uart && !strcmp(text, "clocks"))
        print_clock_diagnostics();
    else if (!reply_to_uart && !strcmp(text, "status"))
        print_usb_status();
    else if (!reply_to_uart && current_mode == MODE_UART_LAB && !strcmp(text, "next"))
    {
        uart_test_select(uart_test_current_index() + 1);
        print_usb_status();
    }
    else if (!reply_to_uart && current_mode == MODE_UART_LAB && !strcmp(text, "repeat"))
        uart_test_transmit();
    else if (!strcmp(text, "info"))
        print_message("RP2350 GreyCat; 2 LEDs; 3 buttons; external SPI NOR.\r\nLab record marker: "
                      "GREYCAT_LAB_V1 (%c).\r\n",
                      *(volatile const char *)lab_record);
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
        }
        else
            print_message("Incorrect training value. Try hint.\r\n");
    }
    else if (!strcmp(text, "mode"))
        select_next_mode();
    else if (!strcmp(text, "reset"))
    {
        game_state = GAME_IDLE;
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
        print_usb_status();
    }
    else if (pressed_buttons & BUTTON_A_MASK)
    {
        uart_test_transmit();
    }
    uart_test_update(now_us);
    // Binary eye indication: test 1=00, test 2=01, test 3=10.
    uint test_index = uart_test_current_index();
    set_eyes(test_index & 1, test_index & 2);
    return;
}

static void update_led_pet(uint held_buttons, uint64_t now_us)
{
    // A quiet, repeating wink gives the unconnected badge visible life.
    uint blink_phase_ms = (now_us / 1000) % 4000;
    set_eyes((held_buttons & 1) || blink_phase_ms < 100,
             (held_buttons & 2) || (blink_phase_ms >= 180 && blink_phase_ms < 280));
    return;
}

static void update_reaction_game(uint pressed_buttons, uint64_t now_us)
{
    if (game_state == GAME_IDLE && (pressed_buttons & 1))
    {
        set_eyes(false, false);
        next_event_us = now_us + 1500000 + next_random_number() % 2500000;
        game_state = REACTION_WAITING;
        print_message("Wait for both eyes...\r\n");
    }
    if (game_state == REACTION_WAITING && (pressed_buttons & 2))
    {
        game_state = GAME_IDLE;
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
        set_eyes(false, false);
    }
    else if (game_state == REACTION_GO && now_us - reaction_started_us > 10000000)
    {
        game_state = GAME_IDLE;
        set_eyes(false, false);
        print_message("Timed out. A to retry.\r\n");
    }
    return;
}

static void update_memory_game(uint pressed_buttons, uint64_t now_us)
{
    if (game_state == GAME_IDLE && (pressed_buttons & 1))
    {
        sequence_length = 1;
        memory_sequence[0] = next_random_number() & 1;
        sequence_position = 0;
        game_state = MEMORY_SHOW_EYE;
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
        update_led_pet(held_buttons, now_us);
        break;
    case MODE_REACTION:
        update_reaction_game(pressed_buttons, now_us);
        break;
    case MODE_MEMORY:
        update_memory_game(pressed_buttons, now_us);
        break;
    default:
        break;
    }
}

// Poll USB, physical UART and debounced buttons from a single main loop.
int main(void)
{
    board_init();
    uart_test_select(0);
    sleep_ms(300);
    bool usb_was_connected = false;
    char command_lines[2][96] = {{0}};
    uint command_lengths[2] = {0};
    bool command_overflow[2] = {0};
    uint stable_buttons = 0, previous_raw_buttons = 0;
    uint64_t last_button_change_us = 0;
    while (true)
    {
        // Print when a terminal opens, rather than losing the banner at boot.
        bool usb_is_connected = stdio_usb_connected();
        if (usb_is_connected && !usb_was_connected)
            print_startup_message();
        usb_was_connected = usb_is_connected;
        for (uint channel = 0; channel < 2; channel++)
        {
            int received_character =
                channel ? (uart_is_readable(uart1) ? uart_getc(uart1) : -1) : getchar_timeout_us(0);
            if (received_character < 0)
                continue;
            if (received_character == '\r' || received_character == '\n')
            {
                if (command_overflow[channel])
                    print_message("Command too long.\r\n");
                else if (command_lengths[channel])
                {
                    command_lines[channel][command_lengths[channel]] = 0;
                    reply_to_uart = (channel == 1);
                    handle_console_command(command_lines[channel]);
                    reply_to_uart = false;
                }
                command_lengths[channel] = 0;
                command_overflow[channel] = false;
            }
            else if (received_character == 8 || received_character == 127)
            {
                if (command_lengths[channel])
                    command_lengths[channel]--;
            }
            else if (received_character >= 32 && received_character < 127)
            {
                if (command_lengths[channel] < 95)
                    command_lines[channel][command_lengths[channel]++] = received_character;
                else
                    command_overflow[channel] = true;
            }
        }
        uint64_t now_us = time_us_64();
        uint raw_buttons =
            (!gpio_get(BUTTON_A)) | ((!gpio_get(BUTTON_B)) << 1) | ((!gpio_get(BUTTON_MODE)) << 2);
        if (raw_buttons != previous_raw_buttons)
        {
            previous_raw_buttons = raw_buttons;
            last_button_change_us = now_us;
        }
        // Accept a transition only after it remains stable for 25 ms.
        // A held button produces one press event, not a new event each loop.
        uint pressed_buttons = 0;
        if (raw_buttons != stable_buttons && now_us - last_button_change_us >= DEBOUNCE_US)
        {
            pressed_buttons = raw_buttons & ~stable_buttons;
            stable_buttons = raw_buttons;
        }
        update_current_mode(pressed_buttons, stable_buttons, now_us);
        sleep_ms(1);
    }
}
