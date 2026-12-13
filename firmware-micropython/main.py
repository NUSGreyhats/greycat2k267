from machine import Pin, I2C
import _thread
import framebuf
import random
import time
import ssd1306

# ==================================================
# OLED SETUP
# ==================================================

sda = Pin(26, Pin.IN, Pin.PULL_UP)#, drive=Pin.OUT_PP)
scl = Pin(27, Pin.IN, Pin.PULL_UP)#, drive=Pin.OUT_PP)

i2c = I2C(1, sda=sda, scl=scl, freq=300000)

time.sleep_ms(500)

print("I2C devices:", [hex(addr) for addr in i2c.scan()])

oled = ssd1306.SSD1306_I2C(
    128,
    64,
    i2c,
    addr=0x3C,
)

oled_lock = _thread.allocate_lock()
display_error = None

# ==================================================
# BUTTONS AND LEDS
# ==================================================

button_up = Pin(20, Pin.IN)       # SW6
button_down = Pin(19, Pin.IN)     # SW2
button_select = Pin(21, Pin.IN)  # SW7

buttons = [button_up, button_down, button_select]

was_pressed = [False, False, False]
debounce_ms = 200

last_press = [
    time.ticks_add(time.ticks_ms(), -debounce_ms)
    for _ in buttons
]

led_d3 = Pin(29, Pin.OUT, value=0)
led_d4 = Pin(1, Pin.OUT, value=0)

# ==================================================
# ORIENTATION
# Start in portrait mode.
# ==================================================

portrait = True

screen_width = 64
screen_height = 128

portrait_buffer = bytearray(64 * 128 // 8)

portrait_canvas = framebuf.FrameBuffer(
    portrait_buffer,
    64,
    128,
    framebuf.MONO_VLSB,
)

canvas = portrait_canvas


def set_orientation(use_portrait):
    global portrait, screen_width, screen_height, canvas

    portrait = use_portrait

    if portrait:
        screen_width = 64
        screen_height = 128
        canvas = portrait_canvas
    else:
        screen_width = 128
        screen_height = 64
        canvas = oled


def copy_portrait_to_oled():
    """
    Rotate the 64x128 canvas into the 128x64 OLED.

    Portrait mode does not use the display lock.
    """
    oled.fill(0)

    for y in range(128):
        for x in range(64):
            if portrait_canvas.pixel(x, y):
                oled.pixel(y, 63 - x, 1)


# ==================================================
# OLED REFRESH THREAD — CORE 1
# ==================================================

def oled_worker():
    global display_error

    print("OLED core started")

    updates = 0
    start = time.ticks_ms()

    try:
        while True:
            if portrait:
                oled.show()
            else:
                oled_lock.acquire()
                try:
                    oled.show()
                finally:
                    oled_lock.release()

            updates += 1

    except OSError as error:
        elapsed_ms = time.ticks_diff(time.ticks_ms(), start)

        print(
            "Failed after",
            updates,
            "updates and",
            elapsed_ms,
            "ms:",
            error,
        )

        # Scan before telling core 0 to exit.
        try:
            print(
                "Scan after failure:",
                [hex(addr) for addr in i2c.scan()],
            )
        except OSError as scan_error:
            print("Scan failed:", scan_error)

        display_error = error


# ==================================================
# MENU
# ==================================================

menu_items = [
    "LED D3",
    "LED D4",
    "Pong",
    "Rotate",
    "Image",
]

selected_index = 0
menu_first = 0
screen = "welcome"

# ==================================================
# PONG
# ==================================================

PADDLE_W = 2
PADDLE_H = 14
BALL_SIZE = 3

GAME_INTERVAL_MS = 40
WIN_SCORE = 5

player_y = 0
computer_y = 0

ball_x = 0
ball_y = 0
ball_dx = -2
ball_dy = 1

player_score = 0
computer_score = 0
winner = 0

last_game_update = time.ticks_ms()


def reset_ball(direction):
    global ball_x, ball_y
    global ball_dx, ball_dy

    ball_x = screen_width // 2
    ball_y = screen_height // 2

    ball_dx = 2 * direction
    ball_dy = 1


def start_game():
    global player_y, computer_y
    global player_score, computer_score
    global winner, last_game_update

    player_y = (screen_height - PADDLE_H) // 2
    computer_y = (screen_height - PADDLE_H) // 2

    player_score = 0
    computer_score = 0
    winner = 0

    reset_ball(-1)
    last_game_update = time.ticks_ms()

    print("Pong started")


def update_game():
    global player_y, computer_y
    global ball_x, ball_y, ball_dx, ball_dy
    global player_score, computer_score
    global winner, screen

    # Player paddle.
    if button_up.value() == 0:
        player_y -= 2

    if button_down.value() == 0:
        player_y += 2

    # Computer paddle.
    if random.getrandbits(4) == 0:
        computer_y += random.choice((-2, 0, 2))
    else:
        paddle_centre = computer_y + PADDLE_H // 2
        ball_centre = ball_y + BALL_SIZE // 2

        if paddle_centre < ball_centre - 2:
            computer_y += 1
        elif paddle_centre > ball_centre + 2:
            computer_y -= 1

    player_y = max(
        0,
        min(screen_height - PADDLE_H, player_y),
    )

    computer_y = max(
        0,
        min(screen_height - PADDLE_H, computer_y),
    )

    ball_x += ball_dx
    ball_y += ball_dy

    # Top and bottom walls.
    if ball_y <= 0:
        ball_y = 0
        ball_dy = abs(ball_dy)

    elif ball_y >= screen_height - BALL_SIZE:
        ball_y = screen_height - BALL_SIZE
        ball_dy = -abs(ball_dy)

    # Player paddle collision.
    if (
        ball_dx < 0
        and ball_x <= 1 + PADDLE_W
        and ball_x + BALL_SIZE >= 1
        and ball_y + BALL_SIZE > player_y
        and ball_y < player_y + PADDLE_H
    ):
        ball_x = 1 + PADDLE_W
        ball_dx = abs(ball_dx)

    # Computer paddle collision.
    computer_x = screen_width - 1 - PADDLE_W

    if (
        ball_dx > 0
        and ball_x + BALL_SIZE >= computer_x
        and ball_x <= computer_x + PADDLE_W
        and ball_y + BALL_SIZE > computer_y
        and ball_y < computer_y + PADDLE_H
    ):
        ball_x = computer_x - BALL_SIZE
        ball_dx = -abs(ball_dx)

    # Player misses.
    if ball_x + BALL_SIZE < 0:
        computer_score += 1

        if computer_score >= WIN_SCORE:
            winner = 2
            screen = "game_over"
        else:
            reset_ball(1)

    # Computer misses.
    elif ball_x >= screen_width:
        player_score += 1

        if player_score >= WIN_SCORE:
            winner = 1
            screen = "game_over"
        else:
            reset_ball(-1)


# ==================================================
# DRAWING FUNCTIONS
# ==================================================

def draw_large_text(text, x, y):
    """
    Draw the built-in 8x8 font at 2x size.
    Each character occupies 16x16 pixels.
    """
    char_buffer = bytearray(8)

    char_canvas = framebuf.FrameBuffer(
        char_buffer,
        8,
        8,
        framebuf.MONO_VLSB,
    )

    for character in text:
        char_canvas.fill(0)
        char_canvas.text(character, 0, 0, 1)

        for py in range(8):
            for px in range(8):
                if char_canvas.pixel(px, py):
                    canvas.fill_rect(
                        x + px * 2,
                        y + py * 2,
                        2,
                        2,
                        1,
                    )

        x += 16


def draw_welcome():
    canvas.fill(0)

    canvas.text("Hello", 0, 8, 1)
    canvas.text("I'm", 0, 20, 1)

    # Larger text, split to fit 64-pixel portrait width.
    draw_large_text("Grey", 0, 36)
    draw_large_text("Cat", 0, 55)

    canvas.text("Press", 0, 91, 1)
    canvas.text("Select", 0, 103, 1)


def draw_menu():
    global menu_first

    canvas.fill(0)
    canvas.text("MENU", 0, 0, 1)
    canvas.hline(0, 10, screen_width, 1)

    row_height = 12
    visible_rows = (screen_height - 16) // row_height

    if selected_index < menu_first:
        menu_first = selected_index

    if selected_index >= menu_first + visible_rows:
        menu_first = selected_index - visible_rows + 1

    for row in range(visible_rows):
        index = menu_first + row

        if index >= len(menu_items):
            break

        y = 15 + row * row_height

        if index == selected_index:
            canvas.text(">", 0, y, 1)

        if index == 0:
            text = "D3:" + ("ON" if led_d3.value() else "OFF")
        elif index == 1:
            text = "D4:" + ("ON" if led_d4.value() else "OFF")
        else:
            text = menu_items[index]

        canvas.text(text, 10, y, 1)


def draw_game():
    canvas.fill(0)

    canvas.text(str(player_score), 8, 0, 1)

    canvas.text(
        str(computer_score),
        screen_width - 16,
        0,
        1,
    )

    canvas.fill_rect(
        1,
        player_y,
        PADDLE_W,
        PADDLE_H,
        1,
    )

    canvas.fill_rect(
        screen_width - 1 - PADDLE_W,
        computer_y,
        PADDLE_W,
        PADDLE_H,
        1,
    )

    canvas.fill_rect(
        ball_x,
        ball_y,
        BALL_SIZE,
        BALL_SIZE,
        1,
    )


def draw_game_over():
    canvas.fill(0)

    if winner == 1:
        canvas.text("YOU WIN!", 0, 0, 1)
    else:
        canvas.text("CPU WINS", 0, 0, 1)

    canvas.text(
        "{} - {}".format(player_score, computer_score),
        0,
        16,
        1,
    )

    canvas.text("SELECT", 0, 32, 1)
    canvas.text("TO MENU", 0, 42, 1)


def draw_image():
    canvas.fill(0)

    cx = screen_width // 2
    cy = screen_height // 2

    # Smiley outline.
    canvas.line(cx - 12, cy - 20, cx + 12, cy - 20, 1)
    canvas.line(cx - 12, cy + 20, cx + 12, cy + 20, 1)

    canvas.line(cx - 12, cy - 20, cx - 20, cy - 12, 1)
    canvas.line(cx + 12, cy - 20, cx + 20, cy - 12, 1)

    canvas.line(cx - 20, cy - 12, cx - 20, cy + 12, 1)
    canvas.line(cx + 20, cy - 12, cx + 20, cy + 12, 1)

    canvas.line(cx - 20, cy + 12, cx - 12, cy + 20, 1)
    canvas.line(cx + 20, cy + 12, cx + 12, cy + 20, 1)

    # Eyes.
    canvas.fill_rect(cx - 10, cy - 8, 4, 5, 1)
    canvas.fill_rect(cx + 6, cy - 8, 4, 5, 1)

    # Smile.
    canvas.line(cx - 10, cy + 7, cx - 6, cy + 11, 1)
    canvas.line(cx - 6, cy + 11, cx + 6, cy + 11, 1)
    canvas.line(cx + 6, cy + 11, cx + 10, cy + 7, 1)


def draw_contents():
    if screen == "welcome":
        draw_welcome()

    elif screen == "menu":
        draw_menu()

    elif screen == "pong":
        draw_game()

    elif screen == "game_over":
        draw_game_over()

    elif screen == "image":
        draw_image()


def draw_current_screen():
    if portrait:
        # No lock in portrait mode.
        draw_contents()
        copy_portrait_to_oled()

    else:
        # Protect landscape framebuffer updates.
        oled_lock.acquire()

        try:
            draw_contents()
        finally:
            oled_lock.release()


# ==================================================
# STARTUP
# ==================================================

# Start OLED refresh before drawing the welcome screen.
_thread.start_new_thread(oled_worker, ())

draw_current_screen()

print("GreyCat ready")

# ==================================================
# MAIN LOOP — CORE 0
# ==================================================
pressed_events = [False, False, False]
while True:
    if display_error is not None:
        print("OLED error:", display_error)
        break

    now = time.ticks_ms()
    pressed_events[0] = False
    pressed_events[1] = False
    pressed_events[2] = False

    # Detect new button presses.
    for i in range(len(buttons)):
        pressed = buttons[i].value() == 0

        if pressed and not was_pressed[i]:
            elapsed = time.ticks_diff(now, last_press[i])

            if elapsed >= debounce_ms:
                pressed_events[i] = True
                last_press[i] = now

        was_pressed[i] = pressed

    up_pressed = pressed_events[0]
    down_pressed = pressed_events[1]
    select_pressed = pressed_events[2]

    redraw = False

    # ----------------------------------------------
    # WELCOME SCREEN
    # ----------------------------------------------

    if screen == "welcome":
        if select_pressed:
            screen = "menu"
            redraw = True

    # ----------------------------------------------
    # MENU
    # ----------------------------------------------

    elif screen == "menu":
        if up_pressed:
            selected_index = (
                selected_index - 1
            ) % len(menu_items)

            redraw = True

        if down_pressed:
            selected_index = (
                selected_index + 1
            ) % len(menu_items)

            redraw = True

        if select_pressed:
            if selected_index == 0:
                led_d3.value(not led_d3.value())

            elif selected_index == 1:
                led_d4.value(not led_d4.value())

            elif selected_index == 2:
                start_game()
                screen = "pong"

            elif selected_index == 3:
                set_orientation(not portrait)
                menu_first = 0

                print(
                    "Orientation:",
                    "portrait" if portrait else "landscape",
                )

            elif selected_index == 4:
                screen = "image"

            redraw = True

    # ----------------------------------------------
    # PONG
    # ----------------------------------------------

    elif screen == "pong":
        # Hold Up and Down together to return.
        if (
            button_up.value() == 0
            and button_down.value() == 0
        ):
            screen = "menu"
            redraw = True

        elif (
            time.ticks_diff(now, last_game_update)
            >= GAME_INTERVAL_MS
        ):
            last_game_update = now
            update_game()
            redraw = True

    # ----------------------------------------------
    # IMAGE AND GAME OVER
    # ----------------------------------------------

    elif screen == "image" or screen == "game_over":
        if select_pressed:
            screen = "menu"
            redraw = True

    if redraw:
        draw_current_screen()

    # Core 0 only. Core 1 continues OLED refresh.
    time.sleep_ms(2)