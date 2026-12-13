#include <stddef.h>
#include <stdint.h>
#define PICO_FLASH_SIZE_BYTES (16u * 1024u * 1024u)
#define FLASH_SECTOR_SIZE 4096u
#define FLASH_PAGE_SIZE 256u
#define XIP_BASE ((uintptr_t)fake_flash)
#define PICO_OK 0
extern uint8_t fake_flash[PICO_FLASH_SIZE_BYTES];
void flash_range_erase(uint32_t offset, size_t size);
void flash_range_program(uint32_t offset, const uint8_t *data, size_t size);
int flash_safe_execute(void (*fn)(void *), void *arg, uint32_t timeout);
