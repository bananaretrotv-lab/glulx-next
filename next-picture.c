#include "next-picture.h"
#include <arch/zxn.h>
#include <arch/zxn/esxdos.h>
#include <string.h>
#ifdef NEXT_STANDALONE_BLORB
#include "blorb-story.h"
#include "next-png.h"
#include <stdio.h>
extern const char *next_blorb_path;
uint8_t picture_panel_hidden;
static uint8_t picture_ready;
#endif
#ifdef NEXT_ILLUSTRATED_CLOAK
#include <intrinsic.h>
#include <z80.h>
#include "illustrated-layout.h"
#include "story-memory.h"
#define VIDEO_SLOT REG_MMU1
#define VIDEO_WINDOW 0x2000
#define IMAGE_HEIGHT CLOAK_PICTURE_HEIGHT
#else
#define VIDEO_SLOT REG_MMU3
#define VIDEO_WINDOW 0x6000
#define IMAGE_HEIGHT 128
#endif
#ifdef NEXT_CLOAK_AUDIO
extern void next_audio_poll(void);
#endif

enum {
    DISPLAY_CONTROL = 0x69,
    LAYER2_CONTROL = 0x70,
    LAYER2_VISIBLE = 0x80,
    VIDEO_BANK = 44
};

static uint8_t previous_display, previous_mode, previous_layers, previous_bank;
static uint8_t previous_transparency, previous_palette, previous_x, previous_y;
static uint8_t previous_clip[4];
static uint8_t initialized;
#ifdef NEXT_ILLUSTRATED_CLOAK
extern uint8_t story_io_buffer[STORY_BLOCK_SIZE];
#define block story_io_buffer
#else
enum { BLOCK_SIZE = 512 };
static uint8_t block[BLOCK_SIZE];
#endif

static void set_clip(const uint8_t *clip)
{
    uint8_t i;
    ZXN_WRITE_REG(REG_CLIP_WINDOW_CONTROL, RCWC_RESET_LAYER_2_CLIP_INDEX);
    for (i = 0; i < 4; ++i) {
        ZXN_WRITE_REG(REG_CLIP_WINDOW_LAYER_2, clip[i]);
    }
}

void picture_init(void)
{
    static const uint8_t clip[4] = {0, 255, 0, IMAGE_HEIGHT - 1};
    uint8_t i;

    previous_display = ZXN_READ_REG(DISPLAY_CONTROL);
    previous_mode = ZXN_READ_REG(LAYER2_CONTROL);
    previous_layers = ZXN_READ_REG(REG_SPRITE_LAYER_SYSTEM);
    previous_bank = ZXN_READ_REG(REG_LAYER_2_RAM_BANK);
    previous_transparency = ZXN_READ_REG(REG_GLOBAL_TRANSPARENCY_COLOR);
    previous_palette = ZXN_READ_REG(REG_PALETTE_CONTROL);
    previous_x = ZXN_READ_REG(REG_LAYER_2_OFFSET_X);
    previous_y = ZXN_READ_REG(REG_LAYER_2_OFFSET_Y);
    initialized = 1;
    ZXN_WRITE_REG(REG_CLIP_WINDOW_CONTROL, RCWC_RESET_LAYER_2_CLIP_INDEX);
    for (i = 0; i < 4; ++i) {
        previous_clip[i] = ZXN_READ_REG(REG_CLIP_WINDOW_LAYER_2);
        /* Reads do not advance the clip index. Rewriting the same value does. */
        ZXN_WRITE_REG(REG_CLIP_WINDOW_LAYER_2, previous_clip[i]);
    }

    ZXN_WRITE_REG(DISPLAY_CONTROL, previous_display & ~LAYER2_VISIBLE);
    ZXN_WRITE_REG(LAYER2_CONTROL, 0);
    ZXN_WRITE_REG(REG_SPRITE_LAYER_SYSTEM, (previous_layers & ~0x1c) | RSLS_LAYER_PRIORITY_SLU);
    ZXN_WRITE_REG(REG_LAYER_2_RAM_BANK, VIDEO_BANK);
    ZXN_WRITE_REG(REG_GLOBAL_TRANSPARENCY_COLOR, 0xe3);
    ZXN_WRITE_REG(REG_PALETTE_CONTROL, previous_palette & ~4);
    ZXN_WRITE_REG(REG_LAYER_2_OFFSET_X, 0);
    ZXN_WRITE_REG(REG_LAYER_2_OFFSET_Y, 0);
    set_clip(clip);
}

static uint8_t draw_file(uint8_t file, uint8_t png)
{
    uint8_t valid = 1;
    uint16_t offset;
    uint8_t original = ZXN_READ_REG(VIDEO_SLOT);
    uint8_t display = ZXN_READ_REG(DISPLAY_CONTROL);
#ifdef NEXT_ILLUSTRATED_CLOAK
    uint8_t interrupt_state;
#endif

    ZXN_WRITE_REG(DISPLAY_CONTROL, display & ~LAYER2_VISIBLE);
    for (offset = 0; offset < IMAGE_HEIGHT * 256u; offset += sizeof block) {
#ifdef NEXT_CLOAK_AUDIO
        next_audio_poll();
#endif
#ifdef NEXT_STANDALONE_BLORB
        if (png ? !next_png_row(block) : esx_f_read(file, block, sizeof block) != sizeof block) {
#else
        if (esx_f_read(file, block, sizeof block) != sizeof block) {
#endif
            valid = 0;
            break;
        }
#ifdef NEXT_ILLUSTRATED_CLOAK
        interrupt_state = z80_get_int_state();
        intrinsic_di();
#endif
        ZXN_WRITE_REG(VIDEO_SLOT, 2 * VIDEO_BANK + (uint8_t)(offset / 8192));
        memcpy((uint8_t *)VIDEO_WINDOW + offset % 8192, block, sizeof block);
        ZXN_WRITE_REG(VIDEO_SLOT, original);
#ifdef NEXT_ILLUSTRATED_CLOAK
        z80_set_int_state(interrupt_state);
#endif
    }
    if (valid) {
#ifdef NEXT_STANDALONE_BLORB
        valid = png ? next_png_end() : esx_f_read(file, block, 1) == 0;
#else
        valid = esx_f_read(file, block, 1) == 0;
#endif
    }
    esx_f_close(file);
#ifdef NEXT_STANDALONE_BLORB
    picture_ready = valid;
    if (valid && !picture_panel_hidden) {
#else
    if (valid) {
#endif
        ZXN_WRITE_REG(DISPLAY_CONTROL, display | LAYER2_VISIBLE);
    }
    return valid;
}

uint8_t picture_draw(const char *name)
{
    uint8_t file = esx_f_open(name, ESX_MODE_READ | ESX_MODE_OPEN_EXIST);
    return file != 0xff && draw_file(file, 0);
}

#ifdef NEXT_STANDALONE_BLORB
static uint8_t open_png(uint32_t number)
{
    uint32_t length;
    uint8_t file;
    if (!next_blorb_path) {
        return 0xff;
    }
    file = blorb_open_resource(next_blorb_path, "Pict", number, "PNG ", &length);
    if (file == 0xff) {
        return 0xff;
    }
    if (!next_png_begin(file, length)) {
        esx_f_close(file);
        return 0xff;
    }
    return file;
}

uint8_t picture_draw_png(uint32_t number)
{
    uint8_t file = open_png(number);
    return file != 0xff && draw_file(file, 1);
}

uint8_t picture_png_info(uint32_t number)
{
    uint8_t file = open_png(number);
    return file != 0xff && esx_f_close(file) == 0;
}
#endif

void picture_hide(void)
{
#ifdef NEXT_STANDALONE_BLORB
    picture_ready = 0;
#endif
    ZXN_WRITE_REG(DISPLAY_CONTROL, ZXN_READ_REG(DISPLAY_CONTROL) & ~LAYER2_VISIBLE);
}

#ifdef NEXT_STANDALONE_BLORB
static uint8_t *screen_row(uint8_t row)
{
    return (uint8_t *)(0x4000u + (row & 24u) * 256u + (row & 7u) * 32u);
}

static void move_screen_row(uint8_t source, uint8_t destination)
{
    uint8_t plane;
    uint8_t *from = screen_row(source), *to = screen_row(destination);
    for (plane = 0; plane < 8; ++plane) {
        memcpy(to + 256u * plane, from + 256u * plane, 32);
    }
    memcpy((uint8_t *)(0x5800u + 32u * destination), (uint8_t *)(0x5800u + 32u * source), 32);
}

static void clear_screen_row(uint8_t row, uint8_t color)
{
    uint8_t plane;
    uint8_t *pixels = screen_row(row);
    for (plane = 0; plane < 8; ++plane) {
        memset(pixels + 256u * plane, 0, 32);
    }
    memset((uint8_t *)(0x5800u + 32u * row), color, 32);
}

void picture_toggle(void)
{
    enum { CURSOR_Y = 18, WINDOW_Y = 21, WINDOW_HEIGHT = 22, SCROLL_LIMIT = 23, BACKGROUND = 28 };
    const uint8_t *file = (const uint8_t *)stdout;
    /* z88dk's FILE starts at its jump to the output terminal FDSTRUCT. */
    uint8_t *terminal = (uint8_t *)((uint16_t)file[1] | ((uint16_t)file[2] << 8));
    uint8_t cursor = terminal[WINDOW_Y] + terminal[CURSOR_Y], row;
    const uint8_t narrow_start = CLOAK_STATUS_ROW + 1;

    if (!picture_panel_hidden) {
        ZXN_WRITE_REG(DISPLAY_CONTROL, ZXN_READ_REG(DISPLAY_CONTROL) & ~LAYER2_VISIBLE);
        move_screen_row(CLOAK_STATUS_ROW, 0);
        for (row = 1; row <= CLOAK_STATUS_ROW; ++row) {
            clear_screen_row(row, terminal[BACKGROUND]);
        }
        picture_panel_hidden = 1;
        terminal[WINDOW_Y] = 1;
    } else {
        if (cursor < narrow_start) {
            uint8_t rows = cursor < CLOAK_TEXT_ROWS ? cursor : CLOAK_TEXT_ROWS;
            for (row = 0; row < rows; ++row) {
                move_screen_row(cursor - row, 23 - row);
            }
            for (; row < CLOAK_TEXT_ROWS; ++row) {
                clear_screen_row(23 - row, terminal[BACKGROUND]);
            }
            cursor = 23;
        }
        move_screen_row(0, CLOAK_STATUS_ROW);
        for (row = 0; row < CLOAK_STATUS_ROW; ++row) {
            clear_screen_row(row, terminal[BACKGROUND]);
        }
        picture_panel_hidden = 0;
        terminal[WINDOW_Y] = narrow_start;
        if (picture_ready) {
            ZXN_WRITE_REG(DISPLAY_CONTROL, ZXN_READ_REG(DISPLAY_CONTROL) | LAYER2_VISIBLE);
        }
    }
    terminal[WINDOW_HEIGHT] = ACTIVE_TEXT_ROWS;
    terminal[CURSOR_Y] = cursor - terminal[WINDOW_Y];
    terminal[SCROLL_LIMIT] = 0;
}
#endif

void picture_close(void)
{
    if (!initialized) {
        return;
    }
    initialized = 0;
    ZXN_WRITE_REG(DISPLAY_CONTROL, previous_display & ~LAYER2_VISIBLE);
    ZXN_WRITE_REG(REG_LAYER_2_RAM_BANK, previous_bank);
    ZXN_WRITE_REG(LAYER2_CONTROL, previous_mode);
    ZXN_WRITE_REG(REG_SPRITE_LAYER_SYSTEM, previous_layers);
    ZXN_WRITE_REG(REG_GLOBAL_TRANSPARENCY_COLOR, previous_transparency);
    ZXN_WRITE_REG(REG_PALETTE_CONTROL, previous_palette);
    ZXN_WRITE_REG(REG_LAYER_2_OFFSET_X, previous_x);
    ZXN_WRITE_REG(REG_LAYER_2_OFFSET_Y, previous_y);
    set_clip(previous_clip);
    ZXN_WRITE_REG(DISPLAY_CONTROL, previous_display);
}
