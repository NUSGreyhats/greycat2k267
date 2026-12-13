/*
 * Menu mode: a C port of the menu, Pong and smiley from
 * firmware-micropython/main.py. See menu.h for the controls.
 */
#include "common.h"
#include "oled.h"
#include "menu.h"

#define MASK_A 1u
#define MASK_B 2u

typedef enum
{
    SCREEN_LIST,
    SCREEN_PONG,
    SCREEN_GAME_OVER,
    SCREEN_IMAGE
} MenuScreen;

typedef enum
{
    ITEM_D3,
    ITEM_D4,
    ITEM_PONG,
    ITEM_ROTATE,
    ITEM_IMAGE,
    ITEM_COUNT
} MenuItem;

static const char *const item_names[ITEM_COUNT] = {"LED D3", "LED D4", "Pong", "Rotate", "Image"};

static MenuScreen screen = SCREEN_LIST;
static uint selected_item = 0;
static uint first_visible_item = 0;
static bool d3_on = false, d4_on = false;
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
static uint64_t last_game_update_us;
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

// D3 is GP29 (LED_A) and D4 is GP1 (LED_B), the names on the PCB.
static void apply_leds(void)
{
    gpio_put(LED_A, d3_on);
    gpio_put(LED_B, d4_on);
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
    printf("Pong started. Hold A/B to move, A+B to quit.\r\n");
}

static int clamp(int value, int low, int high)
{
    return value < low ? low : value > high ? high : value;
}

static void end_game(bool won)
{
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
    case ITEM_D3:
        d3_on = !d3_on;
        apply_leds();
        printf("Menu: D3 %s\r\n", d3_on ? "on" : "off");
        break;
    case ITEM_D4:
        d4_on = !d4_on;
        apply_leds();
        printf("Menu: D4 %s\r\n", d4_on ? "on" : "off");
        break;
    case ITEM_PONG:
        start_game(now_us);
        screen = SCREEN_PONG;
        break;
    case ITEM_ROTATE:
        oled_set_portrait(!oled_is_portrait());
        first_visible_item = 0;
        printf("Menu: display %s\r\n", oled_is_portrait() ? "portrait" : "landscape");
        break;
    case ITEM_IMAGE:
        screen = SCREEN_IMAGE;
        printf("Menu: image. B for menu.\r\n");
        break;
    default:
        break;
    }
    screen_changed();
}

void menu_enter(void)
{
    screen = SCREEN_LIST;
    apply_leds();
    screen_changed();
    printf("Menu: A next item, B select. Now: %s\r\n", item_names[selected_item]);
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
            printf("Pong stopped.\r\n");
            screen_changed();
        }
        else if (now_us - last_game_update_us >= GAME_INTERVAL_US)
        {
            last_game_update_us = now_us;
            update_game(held_buttons);
            screen_changed();
        }
        break;
    case SCREEN_GAME_OVER:
    case SCREEN_IMAGE:
        if (pressed_buttons & MASK_B)
        {
            screen = SCREEN_LIST;
            screen_changed();
        }
        break;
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
        if (index == ITEM_D3)
            oled_text(d3_on ? "D3:ON" : "D3:OFF", 10, y);
        else if (index == ITEM_D4)
            oled_text(d4_on ? "D4:ON" : "D4:OFF", 10, y);
        else
            oled_text(item_names[index], 10, y);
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

static void draw_game_over(void)
{
    char score[16];
    oled_text(player_won ? "YOU WIN!" : "CPU WINS", 0, 0);
    snprintf(score, sizeof score, "%d - %d", player_score, computer_score);
    oled_text(score, 0, 16);
    oled_text("B: menu", 0, 32);
}

// Smiley from main.py draw_image(), centred on the canvas.
static void draw_image(void)
{
    int cx = oled_width() / 2, cy = oled_height() / 2;
    oled_line(cx - 12, cy - 20, cx + 12, cy - 20, true);
    oled_line(cx - 12, cy + 20, cx + 12, cy + 20, true);
    oled_line(cx - 12, cy - 20, cx - 20, cy - 12, true);
    oled_line(cx + 12, cy - 20, cx + 20, cy - 12, true);
    oled_line(cx - 20, cy - 12, cx - 20, cy + 12, true);
    oled_line(cx + 20, cy - 12, cx + 20, cy + 12, true);
    oled_line(cx - 20, cy + 12, cx - 12, cy + 20, true);
    oled_line(cx + 20, cy + 12, cx + 12, cy + 20, true);
    oled_fill_rect(cx - 10, cy - 8, 4, 5, true);
    oled_fill_rect(cx + 6, cy - 8, 4, 5, true);
    oled_line(cx - 10, cy + 7, cx - 6, cy + 11, true);
    oled_line(cx - 6, cy + 11, cx + 6, cy + 11, true);
    oled_line(cx + 6, cy + 11, cx + 10, cy + 7, true);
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
    case SCREEN_IMAGE:
        draw_image();
        break;
    }
}
