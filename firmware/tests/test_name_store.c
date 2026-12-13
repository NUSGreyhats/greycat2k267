#include <assert.h>
#include <stdio.h>
#include <string.h>
#define NAME_STORE_TEST
#include "../name_store.c"
uint8_t fake_flash[PICO_FLASH_SIZE_BYTES];
static bool fail_write;
void flash_range_erase(uint32_t offset, size_t size) { memset(fake_flash + offset, 0xff, size); }
void flash_range_program(uint32_t offset, const uint8_t *data, size_t size) { memcpy(fake_flash + offset, data, size); }
int flash_safe_execute(void (*fn)(void *), void *arg, uint32_t timeout)
{
    (void)timeout;
    if (fail_write) return -1;
    fn(arg);
    return 0;
}
static void reboot(void)
{
    strcpy(current, "GreyCat");
    current_font = FONT_AUTO;
    active = -1;
    sequence = 0;
    badge_name_init();
}
int main(void)
{
    memset(fake_flash, 0xff, sizeof fake_flash);
    reboot();
    assert(!strcmp(badge_name_get(), "GreyCat"));
    assert(badge_font_get() == FONT_AUTO);
    NameRecord old = {0};
    old.magic = NAME_MAGIC;
    old.sequence = 3;
    strcpy(old.name, "Legacy");
    old.checksum = checksum(&old);
    memcpy(fake_flash + SLOT0, &old, sizeof old);
    reboot();
    assert(!strcmp(badge_name_get(), "Legacy") && badge_font_get() == FONT_AUTO);
    assert(badge_font_set(FONT_LARGE) == NAME_SAVED);
    reboot();
    assert(!strcmp(badge_name_get(), "Legacy") && badge_font_get() == FONT_LARGE);
    assert(badge_name_set("New") == NAME_SAVED);
    reboot();
    assert(!strcmp(badge_name_get(), "New") && badge_font_get() == FONT_LARGE);
    assert(badge_font_set(FONT_SMALL) == NAME_SAVED);
    reboot();
    assert(badge_font_get() == FONT_SMALL);
    memset(fake_flash, 0xff, sizeof fake_flash);
    reboot();
    assert(badge_name_set("") == NAME_INVALID && badge_name_set("12345678901234567") == NAME_INVALID);
    assert(badge_name_set("Alice") == NAME_SAVED && !strcmp(badge_name_get(), "Alice"));
    reboot();
    assert(!strcmp(badge_name_get(), "Alice"));
    fail_write = true;
    assert(badge_name_set("Bob") == NAME_VOLATILE);
    fail_write = false;
    reboot();
    assert(!strcmp(badge_name_get(), "Alice"));
    assert(badge_name_set("Bob") == NAME_SAVED);
    reboot();
    assert(!strcmp(badge_name_get(), "Bob"));
    fake_flash[SLOT1 + 8] ^= 1;
    reboot();
    assert(!strcmp(badge_name_get(), "Alice"));
    memset(fake_flash + SLOT1, 0x13, FLASH_SECTOR_SIZE);
    assert(badge_name_set("Charlie") == NAME_VOLATILE);
    assert(fake_flash[SLOT1] == 0x13 && !strcmp(badge_name_get(), "Charlie"));
    puts("PASS: name persistence, validation, interrupted writes and unknown data protection");
    return 0;
}
