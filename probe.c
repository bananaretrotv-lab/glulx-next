#include <arch/zxn.h>
#include <arch/zxn/esxdos.h>
#include <input.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "story-memory.h"
#ifdef NEXT_STANDALONE_BLORB
#include "blorb-story.h"
const char *next_blorb_path;
#endif
#ifdef NEXT_STORY_LIBRARY
#include "story-library.h"
extern uint8_t next_glk_has_replay(void);
uint8_t library_completed_sessions;
#ifdef NEXT_PICTURE_PROBE
extern void next_finish_pictures(void);
#endif
#endif
#ifdef NEXT_PICTURE_PROBE
#include "next-picture.h"
#endif
#ifdef VM_SMOKE
#include "vm-smoke.h"
#ifdef VM_COMMAND
#define STORY_NAME "COMMAND.ULX"
#else
#define STORY_NAME "HELLO.ULX"
#endif
#elif defined(GLULXE_TEXT_GAME)
#define STORY_NAME "GAME.ULX"
#elif defined(GLULXE_OPERAND_PROBE)
#define STORY_NAME "COMMAND.ULX"
#else
#define STORY_NAME "STORY.ULX"
#endif

#ifdef NEXT_ILLUSTRATED_CLOAK
uint8_t story_io_buffer[STORY_BLOCK_SIZE];
#define block story_io_buffer
#else
static uint8_t block[STORY_BLOCK_SIZE];
#endif

#ifdef CODE_OVERLAY_PROBE
extern void check_code_overlays(uint8_t file);
#endif
#ifdef GLULXE_OPERAND_PROBE
extern void check_glulxe_operands(uint32_t entry, uint32_t ram_start, uint32_t length);
#endif
#ifdef GLULXE_TEXT_GAME
extern void run_glulxe_text(uint32_t entry, uint32_t ram_start, uint32_t endmem,
    uint32_t stacksize, uint32_t string_table);
#endif

static uint32_t read_be32(const uint8_t *bytes)
{
    return ((uint32_t)bytes[0] << 24) | ((uint32_t)bytes[1] << 16)
        | ((uint32_t)bytes[2] << 8) | bytes[3];
}

#if !defined(VM_SMOKE) && !defined(GLULXE_OPERAND_PROBE) && !defined(GLULXE_TEXT_GAME)
static void check_page_boundary(void)
{
    const uint32_t address = 8190;
    uint8_t original[4];
    uint8_t i, passed;

    for (i = 0; i < sizeof original; ++i) {
        original[i] = story_read_byte(address + i);
    }
    story_write_word(address, 0x1234abcdUL);
    passed = story_read_byte(address) == 0x12
        && story_read_halfword(address + 1) == 0x34ab
        && story_read_byte(address + 3) == 0xcd
        && story_read_word(address) == 0x1234abcdUL;
    for (i = 0; i < sizeof original; ++i) {
        story_write_byte(address + i, original[i]);
    }
    puts(passed ? "PASS: page boundary reads" : "FAIL: page boundary reads");
}
#endif

static void load_and_check(uint8_t file, uint32_t resource_length)
{
    uint32_t length, endmem, stacksize, expected, checksum = 0;
#if defined(VM_SMOKE) || defined(GLULXE_OPERAND_PROBE) || defined(GLULXE_TEXT_GAME)
    uint32_t entry, ram_start;
#endif
#ifdef GLULXE_TEXT_GAME
    uint32_t string_table;
#endif
    uint16_t index;

    if (esx_f_read(file, block, sizeof block) != sizeof block
        || memcmp(block, "Glul", 4) != 0) {
        puts("Invalid ULX header");
        return;
    }

    length = read_be32(block + 12);
    endmem = read_be32(block + 16);
    stacksize = read_be32(block + 20);
    expected = read_be32(block + 32);
#if defined(VM_SMOKE) || defined(GLULXE_OPERAND_PROBE) || defined(GLULXE_TEXT_GAME)
    entry = read_be32(block + 24);
    ram_start = read_be32(block + 8);
#endif
#ifdef GLULXE_TEXT_GAME
    string_table = read_be32(block + 28);
#endif
    if (length < STORY_BLOCK_SIZE || length % STORY_BLOCK_SIZE
        || length > resource_length || length > STORY_CAPACITY || endmem < length) {
        puts("ULX size outside probe limits");
        return;
    }

    for (uint32_t position = 0; position < length; position += STORY_BLOCK_SIZE) {
        if (position && esx_f_read(file, block, sizeof block) != sizeof block) {
            puts("Story read failed");
            return;
        }
        story_write_block(position, block);
    }

    for (uint32_t position = 0; position < length; position += STORY_BLOCK_SIZE) {
        story_read_block(position, block);
        for (index = 0; index < sizeof block; index += 4) {
            if (position || index != 32)
                checksum += read_be32(block + index);
        }
    }

#ifdef NEXT_STANDALONE_BLORB
    if (checksum != expected) {
        puts("Invalid story checksum");
    }
#else
    printf("Story: %lu bytes\n", (unsigned long)length);
    printf("VM RAM: %lu bytes\n", (unsigned long)endmem);
    printf("VM stack: %lu bytes\n", (unsigned long)stacksize);
    printf("Checksum: %08lX\n", (unsigned long)checksum);
    puts(checksum == expected ? "PASS: banked story load" : "FAIL: checksum mismatch");
#endif
#ifdef VM_SMOKE
    if (checksum == expected) {
        if (endmem > STORY_CAPACITY
            || ram_start < STORY_BLOCK_SIZE || ram_start > length || entry >= length) {
            puts("Unsupported story memory layout");
            return;
        }
        for (uint32_t address = length; address < endmem; ++address) {
            story_write_byte(address, 0);
        }
        run_smoke_story(entry, ram_start, endmem, story_read_byte, story_write_byte);
    }
#elif defined(GLULXE_OPERAND_PROBE)
    if (checksum == expected) {
        check_glulxe_operands(entry, ram_start, length);
    }
#elif defined(GLULXE_TEXT_GAME)
    if (checksum == expected && endmem <= STORY_CAPACITY && entry < length
        && ram_start >= STORY_BLOCK_SIZE && ram_start <= length && endmem % sizeof block == 0
        && stacksize >= STORY_BLOCK_SIZE && stacksize <= VM_STACK_CAPACITY
#ifdef NEXT_SAVE_RESTORE
        && endmem - ram_start <= STATE_RAM_CAPACITY
#endif
        ) {
        memset(block, 0, sizeof block);
        for (uint32_t address = length; address < endmem; address += sizeof block) {
            story_write_block(address, block);
        }
        run_glulxe_text(entry, ram_start, endmem, stacksize, string_table);
#ifdef NEXT_STORY_LIBRARY
        ++library_completed_sessions;
#endif
        return;
    }
#else
    if (checksum == expected && length >= 8194) {
        check_page_boundary();
#ifdef CODE_OVERLAY_PROBE
        check_code_overlays(file);
#endif
    }
#endif
}

int main(void)
{
    uint8_t file;
#ifdef NEXT_STORY_LIBRARY
    uint8_t refresh = 1;
#endif
    uint8_t original_speed = ZXN_READ_REG(REG_TURBO_MODE) & 3;
#ifdef NEXT_BLACK_THEME
    uint8_t original_border = (*(volatile uint8_t *)0x5c48 >> 3) & 7;
#endif
    story_memory_init();
    ZXN_WRITE_REG(REG_TURBO_MODE, 3);
#ifdef NEXT_BLACK_THEME
    zx_border(0);
    zx_cls(0x47);
#else
    zx_cls(0x38);
#endif
    puts("Glulx Next loader probe");
#ifdef NEXT_STORY_LIBRARY
    for (;;) {
        uint32_t length;
        uint8_t asset_directory;
        uint8_t low = ZXN_READ_REG(REG_MMU6);
        uint8_t high = ZXN_READ_REG(REG_MMU7);
        ZXN_WRITE_REG(REG_MMU6, 84);
        ZXN_WRITE_REG(REG_MMU7, 85);
        file = library_choose(&length, refresh, &asset_directory);
        refresh = 0;
        ZXN_WRITE_REG(REG_MMU6, low);
        ZXN_WRITE_REG(REG_MMU7, high);
        if (file == 0xff) {
            break;
        }
        putchar(12);
        load_and_check(file, length);
        esx_f_close(file);
        if (!next_glk_has_replay()) {
            puts("Press a key for the library");
            in_wait_nokey();
            in_wait_key();
            in_wait_nokey();
        }
#ifdef NEXT_PICTURE_PROBE
        next_finish_pictures();
#endif
        if (asset_directory && (esx_f_chdir("..") != 0 || esx_f_chdir("..") != 0)) {
            puts("Cannot return to library folder");
            break;
        }
        zx_cls(0x38);
    }
#else
#ifdef NEXT_STANDALONE_BLORB
    {
        uint32_t length;
        uint8_t low = ZXN_READ_REG(REG_MMU6);
        uint8_t high = ZXN_READ_REG(REG_MMU7);
        ZXN_WRITE_REG(REG_MMU6, 84);
        ZXN_WRITE_REG(REG_MMU7, 85);
        next_blorb_path = "GAME.GBLORB";
        file = blorb_open_story(next_blorb_path, &length, NULL, 0);
        if (file == 0xff) {
            next_blorb_path = "GAME.GLB";
            file = blorb_open_story(next_blorb_path, &length, NULL, 0);
        }
        if (file == 0xff) {
            next_blorb_path = NULL;
            file = blorb_open_story(STORY_NAME, &length, NULL, 0);
        }
        ZXN_WRITE_REG(REG_MMU6, low);
        ZXN_WRITE_REG(REG_MMU7, high);
        if (file == 0xff) {
            puts("No valid GAME.GBLORB, GAME.GLB or " STORY_NAME);
        } else {
            load_and_check(file, length);
            esx_f_close(file);
        }
    }
#else
    file = esx_f_open(STORY_NAME, ESX_MODE_READ | ESX_MODE_OPEN_EXIST);
    if (file == 0xff) {
        puts("Cannot open " STORY_NAME);
    } else {
        load_and_check(file, STORY_CAPACITY);
        esx_f_close(file);
    }
#endif
    ZXN_WRITE_REG(REG_TURBO_MODE, original_speed);
    puts("Press a key to exit");
    in_wait_nokey();
    in_wait_key();
#ifdef NEXT_PICTURE_PROBE
    next_finish_pictures();
#endif
#endif
#ifdef NEXT_STORY_LIBRARY
    ZXN_WRITE_REG(REG_TURBO_MODE, original_speed);
#endif
#ifdef NEXT_BLACK_THEME
    zx_border(original_border);
#endif
    return 0;
}
