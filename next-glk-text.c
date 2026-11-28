#include "glulxe.h"
#include <arch/zxn.h>
#include <arch/zxn/esxdos.h>
#include <stdio.h>
#include <stdlib.h>
#if defined(NEXT_STORY_LIBRARY) && defined(NEXT_CLOAK_PROBE)
#include <string.h>
#endif
#ifdef NEXT_ILLUSTRATED_CLOAK
#include <z80.h>
#include "illustrated-layout.h"
#ifndef NEXT_STANDALONE_BLORB
static uint8_t sound_channel;
#include "next-ay.h"
#ifdef NEXT_CLOAK_AUDIO
#include "next-audio.h"
uint8_t next_audio_samples[2][NEXT_AUDIO_BLOCK_BYTES];
static uint8_t pcm_enabled;
extern uint8_t pcm_start(void);
extern void pcm_refill(void), pcm_clack(void), pcm_stop(void);
static void call_pcm(void (*action)(void));
#endif

static void stop_sound(void)
{
    stop_ay_hook();
}

static glui32 play_hook_sound(void)
{
#ifdef NEXT_CLOAK_AUDIO
    if (pcm_enabled) {
        call_pcm(pcm_clack);
        return 1;
    }
#endif
    return play_ay_hook();
}
#endif
#endif

static glui32 line_address, line_capacity;
static uint8_t iosys, window, current_window;
#ifdef NEXT_PICTURE_PROBE
static uint8_t graphics_window;
extern uint8_t next_draw_picture(const char *name, uint32_t number);
#ifdef NEXT_ILLUSTRATED_CLOAK
extern void next_hide_picture(void);
#endif
#endif
#ifdef NEXT_CLOAK_PROBE
static uint8_t status_window;
static glui32 filter_routine;
enum { FIRST_MEMORY_STREAM = 4, MEMORY_STREAMS = 4 };
typedef struct {
    glui32 address, capacity, position, written;
    uint8_t open;
} MemoryStream;
static MemoryStream memory_streams[MEMORY_STREAMS];
extern void cloak_status_char(uint8_t ch);
#ifdef NEXT_ILLUSTRATED_CLOAK
extern void cloak_status_refresh(void);
#endif
extern uint8_t cloak_status_call(glui32 selector, glui32 count, glui32 *args, glui32 *result);
extern void cloak_print_compressed(glui32 address, void (*emit)(uint8_t));
extern void execute_loop_to_frame(glui32 caller);

static void restore_screen_bank(uint16_t saved)
{
    ZXN_WRITE_REG(REG_MMU6, (uint8_t)saved);
    ZXN_WRITE_REG(REG_MMU7, (uint8_t)(saved >> 8));
}

static uint16_t map_code_bank(uint16_t pages)
{
    uint16_t saved = ZXN_READ_REG(REG_MMU6);
    saved |= (uint16_t)ZXN_READ_REG(REG_MMU7) << 8;
    restore_screen_bank(pages);
    return saved;
}

#ifdef NEXT_STANDALONE_BLORB
#include "blorb-story.h"
#include "next-png.h"
#include "next-picture.h"
extern void next_toggle_picture(void);
extern const char *next_blorb_path;
extern uint8_t next_audio_active, next_audio_half;
extern void standalone_sound_stop(void);
extern void standalone_sound_refill(uint8_t half);
extern glui32 standalone_sound_glk(glui32 selector, glui32 count, glui32 *args);

uint8_t next_png_begin(uint8_t file, uint32_t length)
{
    uint16_t saved = map_code_bank((209u << 8) | 208u);
    uint8_t result = banked_png_begin(file, length);
    restore_screen_bank(saved);
    return result;
}

uint8_t next_png_row(uint8_t *pixels)
{
    uint16_t saved = map_code_bank((209u << 8) | 208u);
    uint8_t result = banked_png_row(pixels);
    restore_screen_bank(saved);
    return result;
}

uint8_t next_png_end(void)
{
    uint16_t saved = map_code_bank((209u << 8) | 208u);
    uint8_t result = banked_png_end();
    restore_screen_bank(saved);
    return result;
}

uint8_t next_open_sound(uint32_t number, uint32_t *length)
{
    uint16_t saved = map_code_bank((85u << 8) | 84u);
    uint8_t file = next_blorb_path
        ? blorb_open_resource(next_blorb_path, "Snd ", number, "FORM", length) : 0xff;
    restore_screen_bank(saved);
    return file;
}

static void write_picture_dimension(glui32 address, uint16_t value)
{
    if (address == 0xffffffffUL) {
        StkW4(stackptr, value);
        stackptr += 4;
    } else if (address) {
        MemW4(address, value);
    }
}

void next_audio_shutdown(void)
{
    uint16_t saved = map_code_bank((87u << 8) | 86u);
    standalone_sound_stop();
    restore_screen_bank(saved);
}

void next_audio_poll(void)
{
    if (next_audio_active) {
        uint8_t half = IO_DMA & 1;
        if (half != next_audio_half) {
            uint16_t saved = map_code_bank((87u << 8) | 86u);
            standalone_sound_refill(half);
            restore_screen_bank(saved);
        }
    }
}
#endif

#ifdef NEXT_SAVE_RESTORE
#include "next-state.h"
extern glui32 state_transfer(glui32 argument, uint8_t operation);
extern uint8_t save_glk(glui32 selector, glui32 count, glui32 *args,
    uint8_t main_window, uint8_t status_window, uint8_t picture_window, glui32 *result);
extern glui32 save_main_rock, save_status_rock, save_picture_rock;

uint32_t next_state_transfer(uint32_t argument, uint8_t operation)
{
    if (operation == NEXT_RESTART) {
        next_audio_shutdown();
    }
    uint16_t saved = map_code_bank((85u << 8) | 84u);
    glui32 result = state_transfer(argument, operation);
    restore_screen_bank(saved);
    return result;
}
#endif

#ifdef NEXT_BANKED_READER
extern void banked_text_char(unsigned char ch, unsigned char replay);
extern void banked_text_flush(unsigned char replay);
extern void banked_text_new_turn(void);

void cloak_text_char(unsigned char ch, unsigned char replay)
{
    uint16_t saved = map_code_bank((85u << 8) | 84u);
    banked_text_char(ch, replay);
    restore_screen_bank(saved);
}

void cloak_text_flush(unsigned char replay)
{
    uint16_t saved = map_code_bank((85u << 8) | 84u);
    banked_text_flush(replay);
    restore_screen_bank(saved);
}

void cloak_text_new_turn(void)
{
    uint16_t saved = map_code_bank((85u << 8) | 84u);
    banked_text_new_turn();
    restore_screen_bank(saved);
}
#endif

#ifdef NEXT_CLOAK_AUDIO
static void call_pcm(void (*action)(void))
{
    uint16_t saved = map_code_bank((85u << 8) | 84u);
    action();
    restore_screen_bank(saved);
}

void next_audio_poll(void)
{
    if (pcm_enabled) {
        IO_DMA = 0xbf;
        if (!(IO_DMA & 0x20)) {
            call_pcm(pcm_refill);
        }
    }
}

void next_audio_shutdown(void)
{
    if (pcm_enabled) {
        call_pcm(pcm_stop);
        pcm_enabled = 0;
    }
}
#endif

int cloak_execute_overlay(int (*handler)(glui32, oparg_t *), glui32 opcode, oparg_t *inst)
{
    uint16_t saved = map_code_bank((75u << 8) | 74u);
    int done = handler(opcode, inst);
    restore_screen_bank(saved);
    return done;
}

/* The opcode overlay uses the decoder bank to store decoded results. */
void cloak_store_operand(glui32 desttype, glui32 destaddr, glui32 value)
{
    restore_screen_bank((73u << 8) | 72u);
    store_operand(desttype, destaddr, value);
    restore_screen_bank((75u << 8) | 74u);
}
#endif
static uint8_t replay[128];
static uint16_t replay_length, replay_position;

void next_glk_prepare(void)
{
#ifdef NEXT_STORY_LIBRARY
    iosys = window = current_window = 0;
    line_address = line_capacity = 0;
    replay_position = replay_length = 0;
#ifdef NEXT_CLOAK_PROBE
    status_window = 0;
    filter_routine = 0;
    memset(memory_streams, 0, sizeof memory_streams);
#endif
#ifdef NEXT_ILLUSTRATED_CLOAK
    graphics_window = sound_channel = 0;
    cloak_text_new_turn();
#endif
#endif
    uint8_t file = esx_f_open("REPLAY.TXT", ESX_MODE_READ | ESX_MODE_OPEN_EXIST);
    if (file != 0xff) {
        replay_length = esx_f_read(file, replay, sizeof replay);
        esx_f_close(file);
        if (replay_length > sizeof replay) {
            fatal_error("Replay read failed");
        }
        puts("Replay mode");
    }
#ifdef NEXT_ILLUSTRATED_CLOAK
    putchar(12);
#endif
#ifdef NEXT_CLOAK_AUDIO
    {
        uint16_t saved = map_code_bank((85u << 8) | 84u);
        pcm_enabled = pcm_start();
        restore_screen_bank(saved);
    }
#endif
}

#ifdef NEXT_STORY_LIBRARY
uint8_t next_glk_has_replay(void)
{
    return replay_length != 0;
}
#endif

#ifdef NEXT_ILLUSTRATED_CLOAK
void next_glk_finish(void)
{
#if defined(NEXT_CLOAK_AUDIO) || defined(NEXT_STANDALONE_BLORB)
    next_audio_shutdown();
#endif
#ifndef NEXT_STANDALONE_BLORB
    stop_sound();
#endif
    cloak_text_flush(replay_length != 0);
}
#endif

void glk_tick(void)
{
#if defined(NEXT_CLOAK_AUDIO) || defined(NEXT_STANDALONE_BLORB)
    static uint8_t ticks;
    if (!(++ticks & 7)) {
        next_audio_poll();
    }
#endif
}

#ifdef NEXT_CLOAK_PROBE
static MemoryStream *find_memory_stream(glui32 id)
{
    if (id < FIRST_MEMORY_STREAM || id >= FIRST_MEMORY_STREAM + MEMORY_STREAMS
        || !memory_streams[id - FIRST_MEMORY_STREAM].open) {
        return NULL;
    }
    return &memory_streams[id - FIRST_MEMORY_STREAM];
}

static void print_glk_char(unsigned char ch)
{
    uint16_t saved;
    MemoryStream *stream;
#ifdef NEXT_SAVE_RESTORE
    if (!iosys) {
        return;
    }
#endif
#if defined(NEXT_CLOAK_AUDIO) || defined(NEXT_STANDALONE_BLORB)
    next_audio_poll();
#endif
    if (iosys == 1) {
        glui32 caller = frameptr;
        glui32 argument = ch;
        saved = map_code_bank((73u << 8) | 72u);
        push_callstub(0, 0);
        enter_function(filter_routine, 1, &argument);
        execute_loop_to_frame(caller);
        restore_screen_bank(saved);
        return;
    }
    stream = find_memory_stream(current_window);
    if (stream) {
        if (stream->position < stream->capacity) {
            MemW1(stream->address + stream->position, ch);
            ++stream->position;
        }
        ++stream->written;
        return;
    }
    if (!current_window) {
        return;
    }
    if (current_window == status_window) {
        saved = map_code_bank((75u << 8) | 74u);
        cloak_status_char(ch);
        restore_screen_bank(saved);
    } else {
#ifdef NEXT_ILLUSTRATED_CLOAK
        cloak_text_char(ch, replay_length != 0);
#else
        putchar(ch);
#endif
    }
}

void (*stream_char_handler)(unsigned char ch) = print_glk_char;

void stream_num(glsi32 value, int inmiddle, int charnum)
{
    char digits[12];
    const char *next;
    if (inmiddle || charnum) {
        fatal_error("Unsupported number continuation");
    }
    ltoa(value, digits, 10);
    next = digits;
    while (*next) {
        print_glk_char((unsigned char)*next++);
    }
}

static glui32 memory_stream_call(glui32 selector, glui32 count, glui32 *args)
{
    uint8_t ix;
    MemoryStream *stream;
    if (selector == 0x48 && count == 0) {
        return current_window;
    }
    if (selector == 0x43 && count == 4 && args[2] == filemode_Write && args[1]) {
        /* ZILF advertises its maximum capture length even for a table
           near the end of memory. Limit writes to the mapped RAM. */
        verify_address_write(args[0], 1);
        for (ix = 0; ix < MEMORY_STREAMS; ++ix) {
            stream = &memory_streams[ix];
            if (!stream->open) {
                stream->address = args[0];
                stream->capacity = endmem - args[0];
                if (stream->capacity > args[1]) {
                    stream->capacity = args[1];
                }
                stream->position = 0;
                stream->written = 0;
                stream->open = 1;
                return FIRST_MEMORY_STREAM + ix;
            }
        }
        return 0;
    }
    if (count) {
        stream = find_memory_stream(args[0]);
        if (selector == 0x47 && count == 1 &&
            (stream || args[0] == window || args[0] == status_window || !args[0])) {
            current_window = (uint8_t)args[0];
            return 0;
        }
        if (stream && selector == 0x46 && count == 1) {
            return stream->position;
        }
        if (stream && selector == 0x44 && count == 2) {
            if (args[1]) {
                MemW4(args[1], 0);
                MemW4(args[1] + 4, stream->written);
            }
            stream->open = 0;
            if (current_window == args[0]) {
                current_window = 0;
            }
            return 0;
        }
    }
    fatal_error_i("Unsupported Glk stream call", selector);
    return 0;
}
#endif

void stream_set_iosys(glui32 system, glui32 rock)
{
#ifdef NEXT_SAVE_RESTORE
    if (!system && !rock) {
        iosys = 0;
        return;
    }
#endif
#ifdef NEXT_CLOAK_PROBE
    if (system == 1) {
        filter_routine = rock;
        iosys = 1;
        return;
    }
#endif
    if (system != 2 || rock != 0) {
        fatal_error("Unsupported output system");
    }
    iosys = 2;
}

#ifdef NEXT_CLOAK_PROBE
void stream_get_iosys(glui32 *system, glui32 *rock)
{
    *system = iosys;
    *rock = iosys == 1 ? filter_routine : 0;
}
#endif

static void print_latin1(glui32 address)
{
    uint8_t ch;
    while ((ch = Mem1(address)) != 0) {
#ifdef NEXT_CLOAK_PROBE
        print_glk_char(ch);
#else
        putchar(ch);
#endif
        ++address;
    }
}

void stream_string(glui32 address, int inmiddle, int bitnum)
{
    uint8_t type;
    if (!iosys || !current_window || inmiddle || bitnum) {
        fatal_error("Unsupported Glulx string stream");
    }
    type = Mem1(address);
    if (type == 0xe0) {
        print_latin1(address + 1);
        return;
    }
#ifdef NEXT_CLOAK_PROBE
    if (type == 0xe1) {
        uint16_t saved = map_code_bank((75u << 8) | 74u);
        cloak_print_compressed(address + 1, print_glk_char);
        restore_screen_bank(saved);
        return;
    }
#endif
    fatal_error_i("Unsupported Glulx string", type);
}

static void select_line(glui32 event)
{
    glui32 length = 0;
    int ch;

    if (!line_capacity) {
        fatal_error("No pending line event");
    }
    verify_address_write(event, 16);
#ifdef NEXT_ILLUSTRATED_CLOAK
    cloak_text_flush(replay_length != 0);
    /* The illustrated Glk dispatcher has the status bank mapped here. */
    cloak_status_refresh();
#endif
    for (;;) {
        if (replay_position < replay_length) {
            ch = replay[replay_position++];
            putchar(ch);
        } else {
            ch = getchar();
        }
        if (ch == '\n' || ch == '\r') {
#ifdef NEXT_STANDALONE_BLORB
            if (length == 1 && story_read_byte(line_address) == '/') {
                next_toggle_picture();
                length = 0;
                fputs("> ", stdout);
                continue;
            }
#endif
            break;
        }
        if (ch == EOF) {
            fatal_error("Keyboard input ended");
        }
        if (length < line_capacity) {
            MemW1(line_address + length, ch);
            ++length;
        }
    }
    MemW4(event, evtype_LineInput);
    MemW4(event + 4, window);
    MemW4(event + 8, length);
    MemW4(event + 12, 0);
    line_capacity = 0;
#ifdef NEXT_ILLUSTRATED_CLOAK
    cloak_text_new_turn();
#endif
}

glui32 perform_glk(glui32 selector, glui32 count, glui32 *args)
{
    glui32 address, length;
#ifdef NEXT_SAVE_RESTORE
    if (selector == 0x20 || selector == 0x21 || selector == 0x40 || selector == 0x42 || selector == 0x44
        || (selector >= 0x62 && selector <= 0x64)) {
        glui32 result;
        uint16_t saved = map_code_bank((85u << 8) | 84u);
        uint8_t handled = save_glk(selector, count, args, window, status_window, graphics_window, &result);
        restore_screen_bank(saved);
        if (handled) {
            return result;
        }
    }
    if (selector == 0x2a && count == 1 && window && args[0] == window) {
        putchar(12);
        cloak_text_new_turn();
        return 0;
    }
#endif

#ifdef NEXT_PICTURE_PROBE
#ifdef NEXT_STANDALONE_BLORB
    if (selector == 0xe0 && count == 3) {
        uint16_t saved = map_code_bank((85u << 8) | 84u);
        uint8_t valid = picture_png_info(args[0]);
        restore_screen_bank(saved);
        if (valid) {
            write_picture_dimension(args[1], 256);
            write_picture_dimension(args[2], CLOAK_PICTURE_HEIGHT);
        }
        return valid;
    }
#endif
#ifdef NEXT_ILLUSTRATED_CLOAK
    static const char *const names[] = {"FOYER.L2", "CLOAK.L2", "HANG.L2", "DROP.L2", "BAR.L2"};
    if (selector == 0x22 && count == 0) {
        return graphics_window ? 9 : status_window ? 3 : window;
    }
    if (selector == 0x2a && count == 1 && graphics_window && args[0] == graphics_window) {
        next_hide_picture();
        return 0;
    }
#endif
    if (selector == 0x23 && count == 5 && window && !graphics_window
        && args[1] == (winmethod_Above | winmethod_Fixed)
        && args[3] == wintype_Graphics) {
#ifdef NEXT_ILLUSTRATED_CLOAK
        if (args[0] != (status_window ? 3 : window) || args[2] != CLOAK_PICTURE_HEIGHT) {
            return 0;
        }
        graphics_window = 8;
#ifdef NEXT_SAVE_RESTORE
        save_picture_rock = args[4];
#endif
#else
        if (args[0] != window || args[2] != 128) {
            return 0;
        }
        graphics_window = 2;
#endif
        return graphics_window;
    }
    if (selector == 0xe1 && count == 4 && graphics_window
        && args[0] == graphics_window && !args[2] && !args[3]) {
#ifdef NEXT_ILLUSTRATED_CLOAK
#ifdef NEXT_STANDALONE_BLORB
        const char *fallback = args[1] >= 1 && args[1] <= sizeof names / sizeof names[0]
            ? names[args[1] - 1] : NULL;
        return next_draw_picture(fallback, args[1]);
#else
        if (args[1] >= 1 && args[1] <= sizeof names / sizeof names[0]) {
            return next_draw_picture(names[args[1] - 1], args[1]);
        }
#endif
#else
        if (args[1] == 1) {
            return next_draw_picture("FOYER.L2", 1);
        }
        if (args[1] == 2) {
            return next_draw_picture("CLOAK.L2", 2);
        }
#endif
#ifndef NEXT_STANDALONE_BLORB
        return 0;
#endif
    }
#endif
#ifdef NEXT_CLOAK_PROBE
    if (count == 1 && selector == 0xa0) {
        uint8_t ch = (uint8_t)args[0];
        return (ch >= 'A' && ch <= 'Z') || (ch >= 0xc0 && ch <= 0xde && ch != 0xd7)
            ? ch + 32 : ch;
    }
    if (count == 1 && selector == 0xa1) {
        uint8_t ch = (uint8_t)args[0];
        return (ch >= 'a' && ch <= 'z') || (ch >= 0xe0 && ch <= 0xfe && ch != 0xf7)
            ? ch - 32 : ch;
    }
    if (selector >= 0x43 && selector <= 0x48) {
        return memory_stream_call(selector, count, args);
    }
    /* Style hints are advisory. This probe uses a single terminal style. */
    if ((selector == 0xb0 && count == 4) || (selector == 0x86 && count == 1)) {
        return 0;
    }
    if (selector == 0x04 && count == 2) {
#ifdef NEXT_STANDALONE_BLORB
        if (args[0] == gestalt_Graphics || args[0] == gestalt_GraphicsTransparency) {
            return 1;
        }
        if (args[0] == gestalt_DrawImage) {
            return args[1] == wintype_Graphics;
        }
#endif
#ifdef NEXT_ILLUSTRATED_CLOAK
        if (args[0] == gestalt_Sound) {
#ifdef NEXT_STANDALONE_BLORB
            return 1;
#else
            return args[1] == 1;
#endif
        }
#endif
        return args[0] == gestalt_Version ? 0x00000706UL : 0;
    }
#ifdef NEXT_ILLUSTRATED_CLOAK
#ifdef NEXT_STANDALONE_BLORB
    if (selector >= 0xf0 && selector <= 0xfa) {
        uint16_t saved = map_code_bank((87u << 8) | 86u);
        glui32 result = standalone_sound_glk(selector, count, args);
        restore_screen_bank(saved);
        return result;
    }
#else
    if (selector == 0xf0 && count == 2) {
        if (args[1]) {
            MemW4(args[1], 0);
        }
        return sound_channel && !args[0] ? 8 : 0;
    }
    if (selector == 0xf2 && count == 1) {
        if (sound_channel) {
            return 0;
        }
        sound_channel = 1;
        return 8;
    }
    if (selector == 0xf3 && count == 1) {
        if (sound_channel && args[0] == 8) {
            stop_sound();
            sound_channel = 0;
        }
        return 0;
    }
    if (selector == 0xf8 && count == 2) {
        return sound_channel && args[0] == 8 && args[1] == 1
            ? play_hook_sound() : 0;
    }
    if (selector == 0xfa && count == 1) {
        if (sound_channel && args[0] == 8) {
            stop_sound();
        }
        return 0;
    }
#endif
#endif
    if ((selector == 0x20 || selector == 0x40 || selector == 0x64)
        && count == 2 && !window && args[0] == 0) {
        if (args[1]) {
            MemW4(args[1], 0);
        }
        return 0;
    }
    if (selector == 0x23 && count == 5 && window && !status_window
        && args[0] == window && args[1] == (winmethod_Above | winmethod_Fixed)
        && args[2] == 0 && args[3] == wintype_TextGrid) {
        /* Cloak initially opens its status grid with no visible rows. */
        status_window = 2;
#ifdef NEXT_SAVE_RESTORE
        save_status_rock = args[4];
#endif
        return status_window;
    }
    if (status_window && selector >= 0x25 && selector <= 0x2b) {
        glui32 result;
        uint8_t handled;
        uint16_t saved = map_code_bank((75u << 8) | 74u);
        handled = cloak_status_call(selector, count, args, &result);
        restore_screen_bank(saved);
        if (handled) {
            return result;
        }
    }
    if (selector == 0x2f && count == 1 && status_window && args[0] == status_window) {
        current_window = status_window;
        return 0;
    }
#endif
    if (selector == 0x23 && count == 5 && !window && args[0] == 0
        && args[1] == 0 && args[2] == 0 && args[3] == wintype_TextBuffer) {
        window = 1;
#ifdef NEXT_SAVE_RESTORE
        save_main_rock = args[4];
#endif
        return window;
    }
    if (selector == 0x2f && count == 1 && window && args[0] == window) {
        current_window = window;
        return 0;
    }
    if (selector == 0xd0 && count == 4 && window && args[0] == window
        && args[2] && !args[3] && !line_capacity) {
        verify_address_write(args[1], args[2]);
        line_address = args[1];
        line_capacity = args[2];
        return 0;
    }
    if (selector == 0xc0 && count == 1) {
        select_line(args[0]);
        return 0;
    }
    if (selector == 0x84 && count == 2 && current_window && !line_capacity) {
        address = args[0];
        length = args[1];
        if (length) {
            verify_address(address, length);
        }
        while (length--) {
#ifdef NEXT_CLOAK_PROBE
            print_glk_char(Mem1(address));
#else
            putchar(Mem1(address));
#endif
            ++address;
        }
        return 0;
    }
    fatal_error_i("Unsupported Glk selector", selector);
    return 0;
}
