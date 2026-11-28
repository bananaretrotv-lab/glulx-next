#include "glulxe.h"
#include "next-state.h"
#include <arch/zxn/esxdos.h>
#include <string.h>

#define SAVE_PATH "GAME.SAV"
#define BACKUP_PATH "GAME.BAK"
#define STAGED_STACK (SAVE_STAGE_OFFSET + STATE_RAM_CAPACITY)
/* Expansion pages 120–127 and 210–217 are free in the standalone profile. */
#define UNDO_RAM (AUX_MEMORY_BASE + 56UL * 8192)
#define UNDO_STACK (AUX_MEMORY_BASE + 146UL * 8192)

extern uint8_t story_io_buffer[STORY_BLOCK_SIZE];
extern void next_audio_poll(void);
#define block story_io_buffer
enum { SAVE_REF = 11, SAVE_STREAM = 12 };
static uint8_t fileref_open, stream_mode;
static glui32 stream_rock;
glui32 save_main_rock, save_status_rock, save_picture_rock;
static glui32 initial_entry, initial_string_table;
static glui32 undo_stack;

static void write_reference(glui32 address, glui32 value)
{
    if (address == 0xffffffffUL) {
        if (stackptr + 4 > stacksize) {
            fatal_error("Glk reference exceeds stack");
        }
        StkW4(stackptr, value);
        stackptr += 4;
    } else if (address) {
        MemW4(address, value);
    }
}

uint8_t save_glk(glui32 selector, glui32 count, glui32 *args,
    uint8_t main_window, uint8_t status_window, uint8_t picture_window, glui32 *result)
{
    *result = 0;
    if (selector == 0x20 && count == 2) {
        if (!args[0] && main_window) {
            *result = main_window;
            write_reference(args[1], save_main_rock);
        } else if (main_window && args[0] == main_window && status_window) {
            *result = status_window;
            write_reference(args[1], save_status_rock);
        } else if (picture_window && args[0] == (status_window ? status_window : main_window)) {
            *result = picture_window;
            write_reference(args[1], save_picture_rock);
        } else {
            write_reference(args[1], 0);
        }
    } else if (selector == 0x21 && count == 1 && args[0]) {
        if (args[0] == main_window) {
            *result = save_main_rock;
        } else if (args[0] == status_window) {
            *result = save_status_rock;
        } else if (args[0] == picture_window) {
            *result = save_picture_rock;
        }
    } else if (selector == 0x40 && count == 2) {
        if (stream_mode && !args[0]) {
            *result = SAVE_STREAM;
        }
        write_reference(args[1], *result ? stream_rock : 0);
    } else if (selector == 0x64 && count == 2) {
        write_reference(args[1], 0);
    } else if (selector == 0x62 && count == 3) {
        if ((args[0] & fileusage_TypeMask) == fileusage_SavedGame
            && (args[1] == filemode_Read || args[1] == filemode_Write)) {
            fileref_open = 1;
            *result = SAVE_REF;
        }
    } else if (selector == 0x63 && count == 1 && args[0] == SAVE_REF) {
        fileref_open = 0;
    } else if (selector == 0x42 && count == 3 && args[0] == SAVE_REF) {
        if (fileref_open && !stream_mode && (args[1] == filemode_Read || args[1] == filemode_Write)) {
            stream_mode = (uint8_t)args[1];
            stream_rock = args[2];
            *result = SAVE_STREAM;
        }
    } else if (selector == 0x44 && count == 2 && args[0] == SAVE_STREAM) {
        stream_mode = 0;
        if (args[1] == 0xffffffffUL) {
            write_reference(args[1], 0);
            write_reference(args[1], 0);
        } else if (args[1]) {
            verify_address_write(args[1], 8);
            MemW4(args[1], 0);
            MemW4(args[1] + 4, 0);
        }
    } else {
        return 0;
    }
    return 1;
}

static uint8_t write_bytes(uint8_t file, const void *bytes, uint16_t length)
{
    return esx_f_write(file, (void *)bytes, length) == length;
}

static uint8_t write_long(uint8_t file, glui32 value)
{
    uint8_t bytes[4];
    bytes[0] = value >> 24;
    bytes[1] = value >> 16;
    bytes[2] = value >> 8;
    bytes[3] = value;
    return write_bytes(file, bytes, sizeof bytes);
}

static uint8_t read_long(uint8_t file, glui32 *value)
{
    uint8_t bytes[4];
    if (esx_f_read(file, bytes, sizeof bytes) != sizeof bytes) {
        return 0;
    }
    *value = ((glui32)bytes[0] << 24) | ((glui32)bytes[1] << 16)
        | ((glui32)bytes[2] << 8) | bytes[3];
    return 1;
}

static uint8_t expect(uint8_t file, const char *text)
{
    uint8_t actual[4];
    return esx_f_read(file, actual, sizeof actual) == sizeof actual
        && !memcmp(actual, text, sizeof actual);
}

static uint8_t write_region(uint8_t file, glui32 address, glui32 length)
{
    while (length) {
        uint16_t bytes = length < sizeof block ? (uint16_t)length : sizeof block;
        next_audio_poll();
        story_read_block(address, block);
        if (!write_bytes(file, block, bytes)) {
            return 0;
        }
        address += bytes;
        length -= bytes;
    }
    return 1;
}

static uint8_t stage_region(uint8_t file, glui32 address, glui32 length)
{
    while (length) {
        uint16_t bytes = length < sizeof block ? (uint16_t)length : sizeof block;
        next_audio_poll();
        if (esx_f_read(file, block, bytes) != bytes) {
            return 0;
        }
        memset(block + bytes, 0, sizeof block - bytes);
        story_write_block(address, block);
        address += bytes;
        length -= bytes;
    }
    return 1;
}

static void install_region(glui32 source, glui32 destination, glui32 length)
{
    glui32 offset;
    for (offset = 0; offset < length; offset += sizeof block) {
        next_audio_poll();
        story_read_block(source + offset, block);
        story_write_block(destination + offset, block);
    }
}

/* z88dk's banked stack accessors already store multi-byte values big-endian. */
static uint8_t validate_stack(glui32 length)
{
    glui32 stub = length - 16;
    glui32 destination = story_read_word(STAGED_STACK + stub);
    glui32 address = story_read_word(STAGED_STACK + stub + 4);
    if (destination > 3
        || (destination == 1 && (address < ramstart || address > endmem - 4))) {
        return 0;
    }
    for (;;) {
        glui32 frame = story_read_word(STAGED_STACK + stub + 12);
        glui32 frame_length, locals;
        if (story_read_word(STAGED_STACK + stub + 8) >= endmem
            || frame > stub || frame & 3 || (frame && frame < 16)
            || stub - frame < 12) {
            return 0;
        }
        frame_length = story_read_word(STAGED_STACK + frame);
        locals = story_read_word(STAGED_STACK + frame + 4);
        if (locals < 12 || locals > frame_length || frame_length > stub - frame
            || (locals & 3) || (frame_length & 3)
            || (destination == 2 && (frame_length - locals < 4 || address > frame_length - locals - 4))) {
            return 0;
        }
        if (!frame) {
            return 1;
        }
        destination = 0;
        stub = frame - 16;
    }
}

/* The last chunk commits a complete snapshot. Alternate files so an interrupted
   write leaves the previous generation readable, including in CSpect. */
static glui32 generation(const char *path)
{
    uint8_t file = esx_f_open(path, ESX_MODE_READ | ESX_MODE_OPEN_EXIST);
    glui32 size, chunk, value = 0;
    struct esx_stat details;
    if (file == 0xff) {
        return 0;
    }
    if (!expect(file, "FORM") || !read_long(file, &size) || !expect(file, "IFZS")
        || esx_f_fstat(file, &details) || details.size < 180 || size != details.size - 8
        || esx_f_seek(file, details.size - 12, ESX_SEEK_SET) != details.size - 12
        || !expect(file, "NGen") || !read_long(file, &chunk) || chunk != 4
        || !read_long(file, &value)) {
        value = 0;
    }
    esx_f_close(file);
    return value;
}

static uint8_t save_to_sd(void)
{
    const glui32 ram_bytes = endmem - ramstart;
    glui32 main = generation(SAVE_PATH), backup = generation(BACKUP_PATH);
    const char *path = main > backup ? BACKUP_PATH : SAVE_PATH;
    glui32 next_generation = (main > backup ? main : backup) + 1;
    uint8_t file = esx_f_open(path, ESX_MODE_WRITE | ESX_MODE_OPEN_CREAT_TRUNC);
    uint8_t valid;
    if (file == 0xff) {
        return 1;
    }
    story_read_block(0, block);
    valid = write_bytes(file, "FORM", 4) && write_long(file, 172 + ram_bytes + stackptr)
        && write_bytes(file, "IFZSIFhd", 8) && write_long(file, 128) && write_bytes(file, block, 128)
        && write_bytes(file, "UMem", 4) && write_long(file, 4 + ram_bytes) && write_long(file, endmem)
        && write_region(file, ramstart, ram_bytes)
        && write_bytes(file, "Stks", 4) && write_long(file, stackptr)
        && write_region(file, VM_STACK_OFFSET, stackptr)
        && write_bytes(file, "NGen", 4) && write_long(file, 4) && write_long(file, next_generation);
    return esx_f_close(file) != 0 || !valid;
}

static uint8_t restore_file(const char *path)
{
    uint8_t file = esx_f_open(path, ESX_MODE_READ | ESX_MODE_OPEN_EXIST);
    const glui32 ram_bytes = endmem - ramstart;
    glui32 size, chunk_size, memory_size, saved_stack = 0;
    struct esx_stat details;
    uint8_t valid = 0;
    uint16_t i;
    if (file == 0xff) {
        return 1;
    }
    if (!expect(file, "FORM") || !read_long(file, &size)
        || esx_f_fstat(file, &details) != 0 || details.size < 8 || size != details.size - 8
        || !expect(file, "IFZS") || !expect(file, "IFhd") || !read_long(file, &chunk_size)
        || chunk_size != 128 || esx_f_read(file, block, 128) != 128) {
        goto done;
    }
    for (i = 0; i < 128; ++i) {
        if (block[i] != story_read_byte(i)) {
            goto done;
        }
    }
    valid = expect(file, "UMem") && read_long(file, &chunk_size) && chunk_size == ram_bytes + 4
        && read_long(file, &memory_size) && memory_size == endmem
        && stage_region(file, SAVE_STAGE_OFFSET, ram_bytes)
        && expect(file, "Stks") && read_long(file, &saved_stack)
        && saved_stack >= 28 && saved_stack <= stacksize && !(saved_stack & 3)
        && size == 172 + ram_bytes + saved_stack
        && stage_region(file, STAGED_STACK, saved_stack) && validate_stack(saved_stack);
done:
    if (esx_f_close(file) != 0 || !valid) {
        return 1;
    }
    install_region(SAVE_STAGE_OFFSET, ramstart, ram_bytes);
    install_region(STAGED_STACK, VM_STACK_OFFSET, saved_stack);
    stackptr = saved_stack;
    return 0;
}

static uint8_t restore_from_sd(void)
{
    glui32 main = generation(SAVE_PATH), backup = generation(BACKUP_PATH);
    if (main >= backup) {
        if (main && !restore_file(SAVE_PATH)) {
            return 0;
        }
        return !backup || restore_file(BACKUP_PATH);
    }
    if (!restore_file(BACKUP_PATH)) {
        return 0;
    }
    return !main || restore_file(SAVE_PATH);
}

glui32 state_transfer(glui32 argument, uint8_t operation)
{
    if (ramstart % STORY_BLOCK_SIZE || endmem % STORY_BLOCK_SIZE
        || endmem - ramstart > STATE_RAM_CAPACITY) {
        return 1;
    }
    if (operation == NEXT_CAPTURE_START) {
        initial_entry = argument;
        initial_string_table = stringtable;
        install_region(ramstart, INITIAL_RAM_OFFSET, endmem - ramstart);
        return 0;
    }
    if (operation == NEXT_RESTART) {
        undo_stack = 0;
        install_region(INITIAL_RAM_OFFSET, ramstart, endmem - ramstart);
        stringtable = initial_string_table;
        return initial_entry;
    }
    if (operation == NEXT_SAVE_UNDO) {
        install_region(ramstart, UNDO_RAM, endmem - ramstart);
        install_region(VM_STACK_OFFSET, UNDO_STACK, stackptr);
        undo_stack = stackptr;
        return 0;
    }
    if (operation == NEXT_RESTORE_UNDO) {
        if (!undo_stack) {
            return 1;
        }
        install_region(UNDO_RAM, ramstart, endmem - ramstart);
        install_region(UNDO_STACK, VM_STACK_OFFSET, undo_stack);
        stackptr = undo_stack;
        undo_stack = 0;
        return 0;
    }
    if (operation == NEXT_HAS_UNDO) {
        return undo_stack ? 0 : 1;
    }
    if (operation == NEXT_DISCARD_UNDO) {
        undo_stack = 0;
        return 0;
    }
    if (argument != SAVE_STREAM || stream_mode != (operation == NEXT_RESTORE ? filemode_Read : filemode_Write)) {
        return 1;
    }
    if (operation == NEXT_RESTORE) {
        if (restore_from_sd()) {
            return 1;
        }
        undo_stack = 0;
        return 0;
    }
    return save_to_sd();
}
