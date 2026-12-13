#include "name_store.h"
#include <stdint.h>
#include <string.h>
#ifdef NAME_STORE_TEST
#include "tests/name_store_fake.h"
#else
#include "hardware/flash.h"
#include "hardware/regs/addressmap.h"
#include "pico/flash.h"
#include "pico/error.h"
#endif

// Reserve two sectors at 8 MiB, away from the program and legacy high-flash data.
#define SLOT0 (8u * 1024u * 1024u)
#define SLOT1 (SLOT0 + FLASH_SECTOR_SIZE)
_Static_assert(SLOT1 + FLASH_SECTOR_SIZE <= PICO_FLASH_SIZE_BYTES, "Name slots exceed flash");
#define NAME_MAGIC 0x47434e31u
#define NAME_MAGIC_V2 0x47434e32u

typedef struct {
    uint32_t magic, sequence, checksum;
    char name[BADGE_NAME_MAX + 1];
    uint8_t font;
} NameRecord;
static char current[BADGE_NAME_MAX + 1] = "GreyCat";
static NameFont current_font = FONT_AUTO;
static int active = -1;
static uint32_t sequence;
static const uint32_t offsets[] = {SLOT0, SLOT1};

static uint32_t checksum(const NameRecord *r)
{
    uint32_t hash = 2166136261u ^ r->sequence;
    for (unsigned i = 0; i < sizeof r->name; ++i)
        hash = (hash ^ (uint8_t)r->name[i]) * 16777619u;
    if (r->magic == NAME_MAGIC_V2)
        hash = (hash ^ r->font) * 16777619u;
    return hash;
}
static bool valid(const NameRecord *r)
{
    return (r->magic == NAME_MAGIC || (r->magic == NAME_MAGIC_V2 && r->font <= FONT_LARGE)) &&
           memchr(r->name, 0, sizeof r->name) &&
           r->name[0] && r->checksum == checksum(r);
}
static const NameRecord *slot(int i)
{
    return (const NameRecord *)(XIP_BASE + offsets[i]);
}
void badge_name_init(void)
{
    for (int i = 0; i < 2; ++i) {
        const NameRecord *r = slot(i);
        if (valid(r) && (active < 0 || (int32_t)(r->sequence - sequence) > 0)) {
            active = i;
            sequence = r->sequence;
            memcpy(current, r->name, sizeof current);
            current_font = r->magic == NAME_MAGIC_V2 ? (NameFont)r->font : FONT_AUTO;
        }
    }
}
const char *badge_name_get(void) { return current; }
NameFont badge_font_get(void) { return current_font; }

typedef struct { uint32_t offset; uint8_t page[FLASH_PAGE_SIZE]; } WriteArgs;
static void write_slot(void *context)
{
    WriteArgs *a = context;
    flash_range_erase(a->offset, FLASH_SECTOR_SIZE);
    flash_range_program(a->offset, a->page, FLASH_PAGE_SIZE);
}
static NameResult save_settings(const char *name, NameFont font)
{
    size_t len = strlen(name);
    if (!len || len > BADGE_NAME_MAX) return NAME_INVALID;
    for (size_t i = 0; i < len; ++i)
        if ((unsigned char)name[i] < 32 || (unsigned char)name[i] > 126) return NAME_INVALID;
    int next = active == 0 ? 1 : 0;
    const uint8_t *bytes = (const uint8_t *)slot(next);
    bool blank = true;
    for (unsigned i = 0; i < FLASH_SECTOR_SIZE; ++i)
        if (bytes[i] != 0xff) { blank = false; break; }
    // Never erase an unknown sector.
    if (!blank && slot(next)->magic != NAME_MAGIC && slot(next)->magic != NAME_MAGIC_V2) {
        memmove(current, name, len + 1);
        current_font = font;
        return NAME_VOLATILE;
    }
    WriteArgs args;
    memset(&args, 0xff, sizeof args);
    args.offset = offsets[next];
    NameRecord record = {0};
    record.magic = NAME_MAGIC_V2;
    record.font = (uint8_t)font;
    record.sequence = sequence + 1;
    memcpy(record.name, name, len + 1);
    record.checksum = checksum(&record);
    memcpy(args.page, &record, sizeof record);
    int result = flash_safe_execute(write_slot, &args, 1000);
    if (result != PICO_OK || !valid(slot(next)) || slot(next)->sequence != record.sequence) {
        memmove(current, name, len + 1);
        current_font = font;
        return NAME_VOLATILE;
    }
    active = next;
    sequence = record.sequence;
    memcpy(current, record.name, sizeof current);
    current_font = font;
    return NAME_SAVED;
}

NameResult badge_name_set(const char *name) { return save_settings(name, current_font); }
NameResult badge_font_set(NameFont font)
{
    if ((unsigned)font > FONT_LARGE) return NAME_INVALID;
    return save_settings(current, font);
}
