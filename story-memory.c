#include "story-memory.h"
#include <arch/zxn.h>
#include <string.h>
#if defined(NEXT_CLOAK_PROBE) || defined(NEXT_STORY_LIBRARY)
#include <intrinsic.h>
#include <z80.h>
#define STORY_SLOT REG_MMU1
#define WINDOW ((uint8_t *)0x2000)
static uint8_t interrupt_state;
#else
#define STORY_SLOT REG_MMU3
#define WINDOW ((uint8_t *)0x6000)
#endif

#define PAGE_SIZE 8192u
#define FIRST_PAGE 64
/* Story pages 64–71, code pages 72–75, VM stack pages 76–83. */

static uint8_t original_page;

void story_memory_init(void)
{
    original_page = ZXN_READ_REG(STORY_SLOT);
}

static uint8_t *map_address(uint32_t address)
{
    uint8_t page = (uint8_t)(address / PAGE_SIZE);
#ifdef NEXT_STANDALONE_BLORB
    /* Preserve the existing low story, stack and save pages. Extend the
       story into pages 128–143 on machines with the 2 MiB expansion. */
    if (address >= AUX_MEMORY_BASE) {
        page -= AUX_MEMORY_BASE / PAGE_SIZE;
    } else if (page >= 8) {
        page += 128 - FIRST_PAGE - 8;
    }
#endif
#if defined(NEXT_CLOAK_PROBE) || defined(NEXT_STORY_LIBRARY)
    /* Keep interrupts out of the ROM window until its original page returns. */
    interrupt_state = z80_get_int_state();
    intrinsic_di();
#endif
    ZXN_WRITE_REG(STORY_SLOT, FIRST_PAGE + page);
    return WINDOW + (uint16_t)(address % PAGE_SIZE);
}

static void restore_story_page(void)
{
    ZXN_WRITE_REG(STORY_SLOT, original_page);
#if defined(NEXT_CLOAK_PROBE) || defined(NEXT_STORY_LIBRARY)
    z80_set_int_state(interrupt_state);
#endif
}

uint8_t story_read_byte(uint32_t address)
{
    uint8_t value = *map_address(address);
    restore_story_page();
    return value;
}

void story_write_byte(uint32_t address, uint8_t value)
{
    *map_address(address) = value;
    restore_story_page();
}

uint16_t story_read_halfword(uint32_t address)
{
    uint16_t high = story_read_byte(address);
    return (high << 8) | story_read_byte(address + 1);
}

uint32_t story_read_word(uint32_t address)
{
    uint32_t high = story_read_halfword(address);
    return (high << 16) | story_read_halfword(address + 2);
}

void story_write_halfword(uint32_t address, uint16_t value)
{
    story_write_byte(address, (uint8_t)(value >> 8));
    story_write_byte(address + 1, (uint8_t)value);
}

void story_write_word(uint32_t address, uint32_t value)
{
    story_write_halfword(address, (uint16_t)(value >> 16));
    story_write_halfword(address + 2, (uint16_t)value);
}

void story_read_block(uint32_t address, uint8_t *buffer)
{
    memcpy(buffer, map_address(address), STORY_BLOCK_SIZE);
    restore_story_page();
}

void story_write_block(uint32_t address, const uint8_t *buffer)
{
    memcpy(map_address(address), buffer, STORY_BLOCK_SIZE);
    restore_story_page();
}

uint8_t vm_stack_read_byte(uint32_t address)
{
    return story_read_byte(VM_STACK_OFFSET + address);
}

uint16_t vm_stack_read_halfword(uint32_t address)
{
    return story_read_halfword(VM_STACK_OFFSET + address);
}

uint32_t vm_stack_read_word(uint32_t address)
{
    return story_read_word(VM_STACK_OFFSET + address);
}

void vm_stack_write_byte(uint32_t address, uint8_t value)
{
    story_write_byte(VM_STACK_OFFSET + address, value);
}

void vm_stack_write_halfword(uint32_t address, uint16_t value)
{
    story_write_halfword(VM_STACK_OFFSET + address, value);
}

void vm_stack_write_word(uint32_t address, uint32_t value)
{
    story_write_word(VM_STACK_OFFSET + address, value);
}
