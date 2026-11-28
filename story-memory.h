#ifndef STORY_MEMORY_H
#define STORY_MEMORY_H

#include <stdint.h>

#define VM_STACK_CAPACITY 65536UL
#define STATE_RAM_CAPACITY 65536UL
#define STORY_BLOCK_SIZE 256
#ifdef NEXT_STANDALONE_BLORB
#define STORY_CAPACITY (192UL * 1024)
#define AUX_MEMORY_BASE STORY_CAPACITY
#else
#define STORY_CAPACITY 65536UL
#define AUX_MEMORY_BASE 0UL
#endif
#define VM_STACK_OFFSET (AUX_MEMORY_BASE + 12UL * 8192)
#define SAVE_STAGE_OFFSET (AUX_MEMORY_BASE + 32UL * 8192)
#define INITIAL_RAM_OFFSET (AUX_MEMORY_BASE + 48UL * 8192)

void story_memory_init(void);
uint8_t story_read_byte(uint32_t address);
uint16_t story_read_halfword(uint32_t address);
uint32_t story_read_word(uint32_t address);
void story_write_byte(uint32_t address, uint8_t value);
void story_write_halfword(uint32_t address, uint16_t value);
void story_write_word(uint32_t address, uint32_t value);
/* Aligned offsets in the banked store. Callers enforce each region's bounds. */
void story_read_block(uint32_t address, uint8_t *buffer);
void story_write_block(uint32_t address, const uint8_t *buffer);

/* Stack addresses are offsets within a separate 64 KiB area. */
uint8_t vm_stack_read_byte(uint32_t address);
uint16_t vm_stack_read_halfword(uint32_t address);
uint32_t vm_stack_read_word(uint32_t address);
void vm_stack_write_byte(uint32_t address, uint8_t value);
void vm_stack_write_halfword(uint32_t address, uint16_t value);
void vm_stack_write_word(uint32_t address, uint32_t value);

#endif
