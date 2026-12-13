#define MENU_TEST
#include "../oled/menu.c"

static void draw(void)
{
    row_count = 0;
    menu_draw(); // The drawing model asserts that every label fits the canvas.
    assert(row_count > 0);
}

int main(void)
{
    menu_enter();
    assert(menu_take_action() == MENU_ACTION_NONE);
    draw();
    assert(!strcmp(row_labels[0], "Pet"));
    fake_now = menu_started_us + 500000;
    menu_update(0, 0, fake_now);
    assert(brightness[LED_A] == brightness[LED_B] && brightness[LED_A] > 0 && brightness[LED_A] < 255);
    fake_now = menu_started_us + 1000000;
    menu_update(0, 0, fake_now);
    assert(brightness[LED_A] == 255 && brightness[LED_B] == 255);
    fake_now = menu_started_us + 2000000;
    menu_update(0, 0, fake_now);
    assert(!levels[LED_A] && !levels[LED_B]);
    const MenuAction actions[] = {MENU_ACTION_PET, MENU_ACTION_REACTION,
        MENU_ACTION_MEMORY, MENU_ACTION_UART, MENU_ACTION_BRIDGE, MENU_ACTION_READER};
    for (uint i = 0; i < sizeof actions / sizeof actions[0]; ++i)
    {
        menu_update(MASK_B, MASK_B, ++fake_now);
        assert(menu_take_action() == actions[i]);
        assert(menu_take_action() == MENU_ACTION_NONE);
        menu_update(MASK_A, MASK_A, ++fake_now);
        draw();
    }
    menu_update(MASK_B, MASK_B, ++fake_now); // Pong
    assert(screen == SCREEN_PONG && menu_take_action() == MENU_ACTION_NONE);
    uint64_t pong_start = pong_started_us;
    menu_update(0, 0, pong_start + 499999);
    assert(levels[LED_B] && !levels[LED_A]);
    menu_update(0, 0, pong_start + 500000);
    assert(!levels[LED_B] && levels[LED_A]);
    menu_update(0, 0, pong_start + 1000000);
    assert(levels[LED_B] && !levels[LED_A]);
    fake_now = pong_start + 1000001;
    menu_update(0, MASK_A | MASK_B, fake_now);
    assert(screen == SCREEN_LIST);
    assert(brightness[LED_A] == led_breath_level(fake_now - menu_started_us));
    assert(brightness[LED_A] == brightness[LED_B]); // Menu breathing resumes after Pong.
    menu_update(MASK_A, MASK_A, ++fake_now);
    menu_update(MASK_B, MASK_B, ++fake_now); // Rotate
    assert(!portrait);
    draw();
    menu_update(MASK_A, MASK_A, ++fake_now);
    menu_update(MASK_B, MASK_B, ++fake_now); // Image
    assert(screen == SCREEN_IMAGE);
    assert(image_frame == 0 && MENU_IMAGE_FRAME_COUNT == 11);
    uint64_t started = image_started_us;
    uint32_t revision = menu_revision();
    menu_update(0, 0, started + (uint64_t)menu_image_duration_ms[0] * 1000 - 1);
    assert(image_frame == 0 && menu_revision() == revision);
    menu_update(0, 0, started + (uint64_t)menu_image_duration_ms[0] * 1000);
    assert(image_frame == 1 && menu_revision() != revision);
    menu_update(0, 0, started + (uint64_t)MENU_IMAGE_CYCLE_MS * 1000);
    assert(image_frame == 0);
    menu_update(0, 0, started + (uint64_t)(100 * MENU_IMAGE_CYCLE_MS +
                menu_image_duration_ms[0] + menu_image_duration_ms[1]) * 1000);
    assert(image_frame == 2); // Long stalls skip to the current frame, without drift.
    for (uint orientation = 0; orientation < 2; ++orientation)
    {
        portrait = orientation != 0;
        lit_pixels = 0;
        menu_draw();
        assert(lit_pixels > 100 && lit_pixels < 4096);
    }
    menu_update(MASK_B, MASK_B, ++fake_now);
    assert(screen == SCREEN_LIST);
    menu_update(MASK_B, MASK_B, ++fake_now);
    assert(screen == SCREEN_IMAGE && image_frame == 0); // Replay starts at frame zero.
    menu_update(MASK_B, MASK_B, ++fake_now);
    portrait = false;
    menu_update(MASK_A, MASK_A, ++fake_now); // Wrap to Pet
    draw();
    assert(!strcmp(row_labels[0], "LED pet"));
    menu_update(MASK_B, MASK_B, ++fake_now);
    menu_enter(); // Re-entering must discard an unconsumed launch request.
    assert(menu_take_action() == MENU_ACTION_NONE);
    for (uint orientation = 0; orientation < 2; ++orientation)
    {
        portrait = orientation != 0;
        for (uint i = 0; i < 9; ++i)
        {
            draw();
            menu_update(MASK_A, MASK_A, ++fake_now);
        }
    }
    puts("PASS: menu order/launches, Pong LED alternation/exit, animation timing/replay and both orientations");
    return 0;
}
