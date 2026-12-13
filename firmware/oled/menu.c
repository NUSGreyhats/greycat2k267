/*
 * Application launcher, Pong and display utilities.
 * See menu.h for the controls.
 */
#ifdef MENU_TEST
#include "../tests/menu_fake.h"
#else
#include "common.h"
#include "oled.h"
#include "display.h"
#endif
#include "menu.h"
#include "menu_image.h"
#include "../led_effects.h"

#define MASK_A 1u
#define MASK_B 2u

typedef enum
{
    SCREEN_LIST,
    SCREEN_PONG,
    SCREEN_GAME_OVER,
    SCREEN_IMAGE,
    SCREEN_SPAM,
    SCREEN_SPAM_RESULT
} MenuScreen;

typedef enum
{
    ITEM_NAME,
    ITEM_PET,
    ITEM_REACTION,
    ITEM_MEMORY,
    ITEM_UART,
    ITEM_IMAGE,
    ITEM_SPAM,
    ITEM_PONG,
    ITEM_ROTATE,
    ITEM_COUNT
} MenuItem;

static const char *const item_names[ITEM_COUNT] = {
    "Name", "LED pet", "Reaction", "Memory", "UART lab",
    "Image", "SpamGame", "Pong", "Rotate"
};
static const char *const short_names[ITEM_COUNT] = {
    "Name", "Pet", "React", "Memory", "UART",
    "Image", "Spam", "Pong", "Rotate"
};
static MenuAction pending_action;
static MenuEvent pending_event;
static uint image_frame;
static uint64_t image_started_us;
static uint64_t menu_started_us;
static uint64_t spam_started_us;
static uint32_t spam_score;
static unsigned spam_seconds;

static void spam_start(uint64_t now_us)
{
    spam_started_us = now_us;
    spam_score = 0;
    spam_seconds = 60;
    /* screen set by caller */
}


static MenuScreen screen = SCREEN_LIST;
static uint selected_item = 0;
static uint first_visible_item = 0;
static uint32_t screen_revision = 0;

// Pong constants and state, as in main.py.
#define PADDLE_W 2
#define PADDLE_H 14
#define BALL_SIZE 3
#define GAME_INTERVAL_US 40000u
#define WIN_SCORE 5

static int player_y, computer_y;
static int ball_x, ball_y, ball_dx, ball_dy;
static int player_score, computer_score;
static bool player_won;
static uint64_t last_game_update_us, pong_started_us;
static uint32_t random_state = 0x9e3779b9u;

static void screen_changed(void)
{
    screen_revision++;
}

// Game-only randomness for the computer paddle, not for secrets.
static uint32_t next_random(void)
{
    random_state ^= (uint32_t)time_us_64();
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return random_state;
}

static void reset_ball(int direction)
{
    ball_x = oled_width() / 2;
    ball_y = oled_height() / 2;
    ball_dx = 2 * direction;
    ball_dy = 1;
}

static void start_game(uint64_t now_us)
{
    player_y = computer_y = (oled_height() - PADDLE_H) / 2;
    player_score = computer_score = 0;
    reset_ball(-1);
    last_game_update_us = now_us;
    pong_started_us = now_us;
    printf("Pong started. Hold A/B to move, A+B to quit.\r\n");
}

static int clamp(int value, int low, int high)
{
    return value < low ? low : value > high ? high : value;
}

static void end_game(bool won)
{
    leds(false, false);
    player_won = won;
    screen = SCREEN_GAME_OVER;
    printf("Pong: %s %d - %d. B for menu.\r\n", won ? "you win" : "CPU wins", player_score,
           computer_score);
}

static void update_game(uint held_buttons)
{
    int width = oled_width(), height = oled_height();

    // B (GP20) was "up" and A (GP19) was "down" in main.py.
    if (held_buttons & MASK_B)
        player_y -= 2;
    if (held_buttons & MASK_A)
        player_y += 2;

    // Computer paddle: mostly track the ball, sometimes wander.
    if ((next_random() & 15) == 0)
    {
        static const int wander[] = {-2, 0, 2};
        computer_y += wander[next_random() % 3];
    }
    else
    {
        int paddle_centre = computer_y + PADDLE_H / 2;
        int ball_centre = ball_y + BALL_SIZE / 2;
        if (paddle_centre < ball_centre - 2)
            computer_y += 1;
        else if (paddle_centre > ball_centre + 2)
            computer_y -= 1;
    }
    player_y = clamp(player_y, 0, height - PADDLE_H);
    computer_y = clamp(computer_y, 0, height - PADDLE_H);

    ball_x += ball_dx;
    ball_y += ball_dy;

    if (ball_y <= 0)
    {
        ball_y = 0;
        ball_dy = abs(ball_dy);
    }
    else if (ball_y >= height - BALL_SIZE)
    {
        ball_y = height - BALL_SIZE;
        ball_dy = -abs(ball_dy);
    }

    if (ball_dx < 0 && ball_x <= 1 + PADDLE_W && ball_x + BALL_SIZE >= 1 &&
        ball_y + BALL_SIZE > player_y && ball_y < player_y + PADDLE_H)
    {
        ball_x = 1 + PADDLE_W;
        ball_dx = abs(ball_dx);
    }

    int computer_x = width - 1 - PADDLE_W;
    if (ball_dx > 0 && ball_x + BALL_SIZE >= computer_x && ball_x <= computer_x + PADDLE_W &&
        ball_y + BALL_SIZE > computer_y && ball_y < computer_y + PADDLE_H)
    {
        ball_x = computer_x - BALL_SIZE;
        ball_dx = -abs(ball_dx);
    }

    if (ball_x + BALL_SIZE < 0)
    {
        computer_score++;
        printf("Pong %d - %d\r\n", player_score, computer_score);
        if (computer_score >= WIN_SCORE)
            end_game(false);
        else
            reset_ball(1);
    }
    else if (ball_x >= width)
    {
        player_score++;
        printf("Pong %d - %d\r\n", player_score, computer_score);
        if (player_score >= WIN_SCORE)
            end_game(true);
        else
            reset_ball(-1);
    }
}

static void select_item(uint64_t now_us)
{
    switch (selected_item)
    {
    case ITEM_NAME:
        pending_action = MENU_ACTION_NAME;
        break;
    case ITEM_PET:
        pending_action = MENU_ACTION_PET;
        break;
    case ITEM_UART:
        pending_action = MENU_ACTION_UART;
        break;
    case ITEM_REACTION:
        pending_action = MENU_ACTION_REACTION;
        break;
    case ITEM_MEMORY:
        pending_action = MENU_ACTION_MEMORY;
        break;
    case ITEM_SPAM:
        spam_start(now_us);
        screen = SCREEN_SPAM;
        break;
    case ITEM_PONG:
        start_game(now_us);
        screen = SCREEN_PONG;
        pending_event = MENU_EVENT_PONG;
        break;
    case ITEM_ROTATE:
        oled_set_portrait(!oled_is_portrait());
        pending_event = oled_is_portrait() ? MENU_EVENT_PORTRAIT : MENU_EVENT_LANDSCAPE;
        first_visible_item = 0;
        printf("Menu: display %s\r\n", oled_is_portrait() ? "portrait" : "landscape");
        break;
    case ITEM_IMAGE:
        pending_action = MENU_ACTION_IMAGE;
        break;
    default:
        break;
    }
    screen_changed();
}

void menu_enter_image(uint64_t now_us)
{
    image_frame = 0;
    image_started_us = now_us;
    pending_action = MENU_ACTION_NONE;
    pending_event = MENU_EVENT_NONE;
    screen = SCREEN_IMAGE;
    screen_changed();
    printf("Image: animated image. B to leave.\r\n");
}

void menu_enter(void)
{
    menu_started_us = time_us_64();
    pending_action = MENU_ACTION_NONE;
    pending_event = MENU_EVENT_NONE;
    screen = SCREEN_LIST;
    leds(false, false);
    screen_changed();
    printf("Menu: A next item, B select. Now: %s\r\n", item_names[selected_item]);
}

MenuAction menu_take_action(void)
{
    MenuAction action = pending_action;
    pending_action = MENU_ACTION_NONE;
    return action;
}

MenuEvent menu_take_event(void)
{
    MenuEvent event = pending_event;
    pending_event = MENU_EVENT_NONE;
    return event;
}

MenuEvent menu_destination(void)
{
    switch (screen)
    {
    case SCREEN_PONG: return MENU_EVENT_PONG;
    case SCREEN_IMAGE: return MENU_EVENT_IMAGE;
    default: return MENU_EVENT_MENU;
    }
}

void menu_update(uint pressed_buttons, uint held_buttons, uint64_t now_us)
{
    switch (screen)
    {
    case SCREEN_LIST:
        if (pressed_buttons & MASK_A)
        {
            selected_item = (selected_item + 1) % ITEM_COUNT;
            printf("Menu > %s\r\n", item_names[selected_item]);
            screen_changed();
        }
        else if (pressed_buttons & MASK_B)
        {
            select_item(now_us);
        }
        break;
    case SCREEN_PONG:
        if ((held_buttons & (MASK_A | MASK_B)) == (MASK_A | MASK_B))
        {
            screen = SCREEN_LIST;
            pending_event = MENU_EVENT_MENU;
            leds(false, false);
            printf("Pong stopped.\r\n");
            screen_changed();
        }
        else
        {
            bool left = led_pong_left(now_us >= pong_started_us ? now_us - pong_started_us : 0);
            leds(!left, left); // Physical left is LED_B; physical right is LED_A.
            if (now_us - last_game_update_us >= GAME_INTERVAL_US)
            {
                last_game_update_us = now_us;
                update_game(held_buttons);
                screen_changed();
            }
        }
        break;
    case SCREEN_SPAM:
    {
        uint64_t elapsed = now_us >= spam_started_us ? now_us - spam_started_us : 0;
        if (elapsed >= 60000000u) {
            screen = SCREEN_SPAM_RESULT;
            spam_seconds = 0;
            screen_changed();
        } else {
            uint remaining = 60u - (uint)(elapsed / 1000000u);
            uint added = ((pressed_buttons & MASK_A) != 0) + ((pressed_buttons & MASK_B) != 0);
            if (added || remaining != spam_seconds) {
                spam_score += added;
                spam_seconds = remaining;
                screen_changed();
            }
        }
        break;
    }
    case SCREEN_SPAM_RESULT:
        if (pressed_buttons & MASK_A) {
            spam_start(now_us);
            screen = SCREEN_SPAM;
            screen_changed();
        } else if (pressed_buttons & MASK_B) {
            screen = SCREEN_LIST;
            pending_event = MENU_EVENT_MENU;
            screen_changed();
        }
        break;
    case SCREEN_IMAGE:
        if (!(pressed_buttons & MASK_B))
        {
            bool left = ((now_us - image_started_us) / 100000u) % 2u == 0;
            leds(!left, left);
            // Use elapsed time so command handling never causes timing drift.
            uint32_t phase = (uint32_t)(((now_us - image_started_us) / 1000u) % MENU_IMAGE_CYCLE_MS);
            uint frame = 0;
            while (frame + 1 < MENU_IMAGE_FRAME_COUNT && phase >= menu_image_duration_ms[frame])
                phase -= menu_image_duration_ms[frame++];
            if (frame != image_frame)
            {
                image_frame = frame;
                screen_changed();
            }
            break;
        }
        // B leaves the animation, just as it leaves the game result screen.
        /* fall through */
    case SCREEN_GAME_OVER:
        if (pressed_buttons & MASK_B)
        {
            screen = SCREEN_LIST;
            pending_event = MENU_EVENT_MENU;
            screen_changed();
        }
        break;
    }
    if (screen != SCREEN_PONG && screen != SCREEN_IMAGE && pending_action == MENU_ACTION_NONE)
    {
        uint64_t elapsed = now_us >= menu_started_us ? now_us - menu_started_us : 0;
        uint8_t level = led_breath_level((elapsed % 1000000u) * 2u);
        led_brightness(LED_B, level);
        led_brightness(LED_A, level);
    }
}

uint32_t menu_revision(void)
{
    return screen_revision;
}

static void draw_list(void)
{
    oled_text("MENU", 0, 0);
    oled_hline(0, 10, oled_width(), true);
    const uint row_height = 12;
    uint visible_rows = (uint)(oled_height() - 16) / row_height;
    if (selected_item < first_visible_item)
        first_visible_item = selected_item;
    if (selected_item >= first_visible_item + visible_rows)
        first_visible_item = selected_item - visible_rows + 1;
    for (uint row = 0; row < visible_rows; row++)
    {
        uint index = first_visible_item + row;
        if (index >= ITEM_COUNT)
            break;
        int y = 15 + (int)(row * row_height);
        if (index == selected_item)
            oled_text(">", 0, y);
        oled_text(oled_is_portrait() ? short_names[index] : item_names[index], 10, y);
    }
}

static void draw_game(void)
{
    char score[8];
    int width = oled_width();
    snprintf(score, sizeof score, "%d", player_score);
    oled_text(score, 8, 0);
    snprintf(score, sizeof score, "%d", computer_score);
    oled_text(score, width - 16, 0);
    oled_fill_rect(1, player_y, PADDLE_W, PADDLE_H, true);
    oled_fill_rect(width - 1 - PADDLE_W, computer_y, PADDLE_W, PADDLE_H, true);
    oled_fill_rect(ball_x, ball_y, BALL_SIZE, BALL_SIZE, true);
}

static void draw_spam(void)
{
    char text[16];
    oled_text("SPAMGAME", 0, 0);
    oled_hline(0, 10, oled_width(), true);
    snprintf(text, sizeof text, "%lu", (unsigned long)spam_score);
    oled_text("Score:", 0, 16);
    oled_text(text, 0, 28);
    if (screen == SCREEN_SPAM) {
        snprintf(text, sizeof text, "Time:%u", spam_seconds);
        oled_text(text, 0, 40);
    } else {
        oled_text("A:retry", 0, 40);
        oled_text("B:menu", 0, 52);
    }
}

static void draw_game_over(void)
{
    char score[16];
    oled_text(player_won ? "YOU WIN!" : "CPU WINS", 0, 0);
    snprintf(score, sizeof score, "%d - %d", player_score, computer_score);
    oled_text(score, 0, 16);
    oled_text("B: menu", 0, 32);
}

// Supplied GIF, preconverted to monochrome and centred in either orientation.
static void draw_image(void)
{
    int left = (oled_width() - MENU_IMAGE_WIDTH) / 2;
    int top = (oled_height() - MENU_IMAGE_HEIGHT) / 2;
    for (int y = 0; y < MENU_IMAGE_HEIGHT; ++y)
        for (int x = 0; x < MENU_IMAGE_WIDTH; ++x)
            if (menu_image_frames[image_frame][y * MENU_IMAGE_STRIDE + x / 8] & (0x80u >> (x % 8)))
                oled_pixel(left + x, top + y, true);
}

void menu_draw(void)
{
    switch (screen)
    {
    case SCREEN_LIST:
        draw_list();
        break;
    case SCREEN_PONG:
        draw_game();
        break;
    case SCREEN_GAME_OVER:
        draw_game_over();
        break;
    case SCREEN_SPAM:
    case SCREEN_SPAM_RESULT:
        draw_spam();
        break;
    case SCREEN_IMAGE:
        draw_image();
        break;
    }
}
