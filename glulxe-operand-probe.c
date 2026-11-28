#include "glulxe.h"
#include "opcodes.h"
#include "story-memory.h"
#include <arch/zxn.h>
#include <input.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef NEXT_SAVE_RESTORE
#include "next-state.h"
#endif
#if defined(NEXT_CLOAK_AUDIO) || defined(NEXT_STANDALONE_BLORB)
extern void next_audio_shutdown(void);
#endif
#ifdef NEXT_PICTURE_PROBE
#include "next-picture.h"
#endif

/* Resident VM state for the two upstream modules linked in this probe. */
glui32 pc, ramstart, endmem, stackptr, frameptr, localsbase, valstackbase;
glui32 stacksize;
static uint8_t saved_low, saved_high, bank_mapped;

static void map_glulxe_bank(void)
{
    saved_low = ZXN_READ_REG(REG_MMU6);
    saved_high = ZXN_READ_REG(REG_MMU7);
    ZXN_WRITE_REG(REG_MMU6, 72);
    ZXN_WRITE_REG(REG_MMU7, 73);
    bank_mapped = 1;
}

static void restore_code_bank(void)
{
    ZXN_WRITE_REG(REG_MMU6, saved_low);
    ZXN_WRITE_REG(REG_MMU7, saved_high);
    bank_mapped = 0;
}

void fatal_error_handler(char *message, char *arg, int useval, glsi32 value)
{
#if defined(NEXT_CLOAK_AUDIO) || defined(NEXT_STANDALONE_BLORB)
    next_audio_shutdown();
#endif
    /* Messages may reside in the active code bank. Restore it after output. */
    puts(message);
    if (arg) {
        puts(arg);
    }
    if (useval) {
#ifdef NEXT_CLOAK_PROBE
        printf("Value: 0x%lX\n", (unsigned long)value);
#else
        printf("Value: %ld\n", (long)value);
#endif
    }
    if (bank_mapped) {
        restore_code_bank();
    }
    puts("Press a key to exit");
    in_wait_nokey();
    in_wait_key();
#ifdef NEXT_PICTURE_PROBE
    next_finish_pictures();
#endif
    exit(EXIT_FAILURE);
}

void verify_address(glui32 address, glui32 size)
{
    if (address >= endmem || size > endmem - address) {
        fatal_error_i("Story address outside memory", address);
    }
}

void verify_address_write(glui32 address, glui32 size)
{
    verify_address(address, size);
    if (address < ramstart) {
        fatal_error("Operand probe: write to ROM");
    }
}

void verify_address_stack(glui32 address, glui32 size)
{
    if (address >= stacksize || size > stacksize - address
        || (size > 1 && (address & (size - 1)))) {
        fatal_error("Glulxe probe: invalid stack access");
    }
}

acceleration_func accel_get_func(glui32 address)
{
    (void)address;
    return NULL;
}

#ifndef NEXT_CLOAK_PROBE
void stream_num(glsi32 value, int inmiddle, int charnum)
{
    (void)value;
    (void)inmiddle;
    (void)charnum;
    fatal_error("Glulxe probe: numeric stream");
}
#endif

#ifdef GLULXE_TEXT_GAME
extern void next_glk_prepare(void);
#ifdef NEXT_ILLUSTRATED_CLOAK
extern void next_glk_finish(void);
#endif
#else
void stream_string(glui32 address, int inmiddle, int bitnum)
{
    (void)address;
    (void)inmiddle;
    (void)bitnum;
    fatal_error("Glulxe probe: string stream");
}

static glui32 decode(oparg_t *args)
{
    const operandlist_t *list;
    uint8_t found;
    glui32 opcode;

    verify_address(pc, 1);
    opcode = story_read_byte(pc++);
    /* The command fixture only uses one- and two-byte opcodes here. */
    if (opcode >= 0xc0) {
        fatal_error("Operand probe: unsupported opcode width");
    }
    if (opcode >= 0x80) {
        verify_address(pc, 1);
        opcode = ((opcode & 0x7f) << 8) | story_read_byte(pc++);
    }

    map_glulxe_bank();
    list = lookup_operandlist(opcode);
    found = list != NULL;
    if (found) {
        parse_operands(args, list);
    }
    restore_code_bank();
    if (!found) {
        fatal_error_i("Operand probe: unknown opcode", opcode);
    }
    return opcode;
}

static void check_nested_call(uint32_t entry)
{
    const glui32 return_value = 0x89abcdefUL;
    glui32 return_pc = pc;
    uint8_t passed;

    /* Place the call stub across the first 8 KiB VM-stack boundary. */
    stackptr = 8180;
    map_glulxe_bank();
    push_callstub(3, 0);
    enter_function(entry, 0, NULL);
    passed = frameptr == 8196 && pc == entry + 3 && stackptr == 8208;
    leave_function();
    pop_callstub(return_value);
    restore_code_bank();
    passed = passed && frameptr == 0 && pc == return_pc
        && localsbase == 12 && valstackbase == 12
        && stackptr == 8184 && vm_stack_read_word(8180) == return_value;
    puts(passed ? "PASS: banked call and return" : "FAIL: banked call and return");
}

void check_glulxe_operands(uint32_t entry, uint32_t ram_start, uint32_t length)
{
    oparg_t args[MAX_OPERANDS];
    uint8_t passed;

    ramstart = ram_start;
    endmem = length;
    stacksize = 65536UL;
    map_glulxe_bank();
    enter_function(entry, 0, NULL);
    restore_code_bank();
    passed = pc == entry + 3 && frameptr == 0 && localsbase == 12
        && valstackbase == 12 && stackptr == 12 && vm_stack_read_word(0) == 12;
    puts(passed ? "PASS: Glulxe entry frame" : "FAIL: Glulxe entry frame");
    passed = decode(args) == op_setiosys && args[0].value == 2 && args[1].value == 0;
    puts(passed ? "PASS: Glulxe setiosys args" : "FAIL: Glulxe setiosys args");
    passed = decode(args) == op_copy && args[0].value == 0 && args[1].desttype == 3;
    puts(passed ? "PASS: Glulxe stack destination" : "FAIL: Glulxe stack destination");
    check_nested_call(entry);
}
#endif

#ifdef GLULXE_TEXT_GAME
glui32 prevpc, stringtable;

#ifdef NEXT_PICTURE_PROBE
static void call_picture_control(void (*routine)(void))
{
#ifdef NEXT_ILLUSTRATED_CLOAK
    uint8_t low = ZXN_READ_REG(REG_MMU6);
    uint8_t high = ZXN_READ_REG(REG_MMU7);
    ZXN_WRITE_REG(REG_MMU6, 84);
    ZXN_WRITE_REG(REG_MMU7, 85);
#endif
    routine();
#ifdef NEXT_ILLUSTRATED_CLOAK
    ZXN_WRITE_REG(REG_MMU6, low);
    ZXN_WRITE_REG(REG_MMU7, high);
#endif
}

void next_finish_pictures(void)
{
    call_picture_control(picture_close);
}

#ifdef NEXT_ILLUSTRATED_CLOAK
void next_hide_picture(void)
{
    call_picture_control(picture_hide);
}
#ifdef NEXT_STANDALONE_BLORB
void next_toggle_picture(void)
{
    call_picture_control(picture_toggle);
}

#endif
#endif

uint8_t next_draw_picture(const char *name, uint32_t number)
{
    uint8_t drawn;
#ifdef NEXT_ILLUSTRATED_CLOAK
    uint8_t low = ZXN_READ_REG(REG_MMU6);
    uint8_t high = ZXN_READ_REG(REG_MMU7);
    ZXN_WRITE_REG(REG_MMU6, 84);
    ZXN_WRITE_REG(REG_MMU7, 85);
#else
    restore_code_bank();
#endif
#ifdef NEXT_STANDALONE_BLORB
    drawn = picture_draw_png(number) || (name && picture_draw(name));
#else
    (void)number;
    drawn = picture_draw(name);
#endif
#ifdef NEXT_ILLUSTRATED_CLOAK
    ZXN_WRITE_REG(REG_MMU6, low);
    ZXN_WRITE_REG(REG_MMU7, high);
#else
    map_glulxe_bank();
#endif
    return drawn;
}
#endif

glui32 *pop_arguments(glui32 count, glui32 address)
{
    static glui32 arguments[8];
    glui32 i;

    if (address || count > 8 || stackptr < valstackbase
        || count * 4 > stackptr - valstackbase) {
        fatal_error("Unsupported argument list");
    }
    for (i = 0; i < count; ++i) {
        stackptr -= 4;
        arguments[i] = Stk4(stackptr);
    }
    return arguments;
}

void run_glulxe_text(uint32_t entry, uint32_t ram_start, uint32_t limit,
    uint32_t stack_limit, uint32_t string_table)
{
#ifdef NEXT_STORY_LIBRARY
    pc = prevpc = stackptr = frameptr = localsbase = valstackbase = 0;
#endif
    ramstart = ram_start;
    endmem = limit;
    stacksize = stack_limit;
    stringtable = string_table;
#ifdef NEXT_SAVE_RESTORE
    if (next_state_transfer(entry, NEXT_CAPTURE_START)) {
        fatal_error("Unsupported restart memory layout");
    }
#endif
    next_glk_prepare();
#ifdef NEXT_PICTURE_PROBE
    call_picture_control(picture_init);
#endif
    map_glulxe_bank();
    init_operands();
    enter_function(entry, 0, NULL);
    execute_loop();
    restore_code_bank();
#ifdef NEXT_ILLUSTRATED_CLOAK
    next_glk_finish();
#endif
    puts("PASS: Glulxe story finished");
}
#endif
