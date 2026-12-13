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
    assert(menu_take_event() == MENU_EVENT_NONE);
    draw();
    assert(!strcmp(row_labels[0], "Name"));
    assert(!strcmp(row_labels[1], "Pet"));
    fake_now = menu_started_us + 250000;
    menu_update(0, 0, fake_now);
    assert(brightness[LED_A] == brightness[LED_B] && brightness[LED_A] > 0 && brightness[LED_A] < 255);
    fake_now = menu_started_us + 500000;
    menu_update(0, 0, fake_now);
    assert(brightness[LED_A] == 255 && brightness[LED_B] == 255);
    fake_now = menu_started_us + 1000000;
    menu_update(0, 0, fake_now);
    assert(!levels[LED_A] && !levels[LED_B]);
    menu_update(MASK_B, MASK_B, ++fake_now); // Name
    assert(menu_take_action() == MENU_ACTION_NAME);
    assert(menu_take_event() == MENU_EVENT_NONE);
    menu_enter();
    menu_update(MASK_A, MASK_A, ++fake_now); // Name -> LED pet
    const MenuAction actions[] = {MENU_ACTION_PET, MENU_ACTION_REACTION,
        MENU_ACTION_MEMORY, MENU_ACTION_UART};
    for (uint i = 0; i < sizeof actions / sizeof actions[0]; ++i)
    {
        menu_update(MASK_B, MASK_B, ++fake_now);
        assert(menu_take_action() == actions[i]);
        if (i + 1 < sizeof actions / sizeof actions[0])
        {
            menu_update(MASK_A, MASK_A, ++fake_now);
            draw();
        }
    }
    menu_update(MASK_A, MASK_A, ++fake_now); // UART lab -> 67
    assert(selected_item == ITEM_IMAGE);
    assert(!strcmp(item_names[selected_item], "Image"));
    menu_update(MASK_B, MASK_B, ++fake_now);
    assert(menu_take_action() == MENU_ACTION_IMAGE);
    menu_enter_image(fake_now);
    assert(screen == SCREEN_IMAGE);
    uint64_t image_start = image_started_us;
    menu_update(0, 0, image_start + 99999);
    assert(levels[LED_B] && !levels[LED_A]);
    menu_update(0, 0, image_start + 100000);
    assert(!levels[LED_B] && levels[LED_A]);
    menu_update(0, 0, image_start + 200000);
    assert(levels[LED_B] && !levels[LED_A]);
    menu_update(MASK_B, MASK_B, ++fake_now);
    assert(screen == SCREEN_LIST && menu_take_event() == MENU_EVENT_MENU);
    menu_update(MASK_A, MASK_A, ++fake_now); // Image -> SpamGame
    assert(selected_item == ITEM_SPAM);
    menu_update(MASK_B, MASK_B, ++fake_now);
    assert(screen == SCREEN_SPAM && spam_score == 0);
    uint64_t spam_start_us = spam_started_us;
    menu_update(MASK_A | MASK_B, MASK_A | MASK_B, spam_start_us + 1000);
    assert(spam_score == 2 && spam_seconds == 60);
    menu_update(MASK_A, MASK_A, spam_start_us + 59999999);
    assert(spam_score == 3 && spam_seconds == 1);
    menu_update(MASK_B, MASK_B, spam_start_us + 60000000);
    assert(screen == SCREEN_SPAM_RESULT && spam_score == 3);
    menu_update(MASK_A, MASK_A, spam_start_us + 60000001);
    assert(screen == SCREEN_SPAM && spam_score == 0);
    menu_update(0, 0, spam_started_us + 60000000);
    menu_update(MASK_B, MASK_B, spam_started_us + 60000001);
    assert(screen == SCREEN_LIST && menu_take_event() == MENU_EVENT_MENU);
    fake_now = spam_started_us + 60000002;
    menu_update(MASK_A, MASK_A, ++fake_now); // SpamGame -> Pong
    assert(menu_take_event() == MENU_EVENT_NONE);
    menu_update(MASK_B, MASK_B, ++fake_now); // Pong
    assert(screen == SCREEN_PONG && menu_take_action() == MENU_ACTION_NONE);
    assert(menu_take_event() == MENU_EVENT_PONG);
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
    assert(menu_take_event() == MENU_EVENT_MENU);
    assert(brightness[LED_A] == led_breath_level(((fake_now - menu_started_us) % 1000000) * 2));
    assert(brightness[LED_A] == brightness[LED_B]); // Menu breathing resumes after Pong.
    menu_update(MASK_A, MASK_A, ++fake_now);
    menu_update(MASK_B, MASK_B, ++fake_now); // Rotate
    assert(!portrait);
    draw();
    menu_update(MASK_A, MASK_A, ++fake_now); // Rotate -> Name
    menu_update(MASK_A, MASK_A, ++fake_now); // Name -> Pet
    menu_update(MASK_A, MASK_A, ++fake_now); // Pet -> Reaction
    menu_update(MASK_A, MASK_A, ++fake_now); // Reaction -> Memory
    menu_update(MASK_A, MASK_A, ++fake_now); // Memory -> UART
    menu_update(MASK_A, MASK_A, ++fake_now); // UART -> 67
    menu_update(MASK_B, MASK_B, ++fake_now); // 67
    assert(menu_take_action() == MENU_ACTION_IMAGE);
    menu_enter_image(fake_now);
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
    assert(menu_take_action() == MENU_ACTION_IMAGE);
    menu_enter_image(fake_now);
    assert(screen == SCREEN_IMAGE && image_frame == 0); // Replay starts at frame zero.
    menu_update(MASK_B, MASK_B, ++fake_now);
    portrait = false;
    for (uint i = 0; i < 4; ++i)
        menu_update(MASK_A, MASK_A, ++fake_now); // Image -> SpamGame -> Pong -> Rotate -> Name
    draw();
    assert(!strcmp(row_labels[1], "LED pet"));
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
