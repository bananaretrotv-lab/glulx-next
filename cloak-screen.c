#include "glulxe.h"
#include <stdint.h>
#include <stdio.h>

enum { MAIN_WINDOW = 1, STATUS_WINDOW = 2, PAIR_WINDOW = 3, ROW_BYTES = 32 };
#ifdef NEXT_ILLUSTRATED_CLOAK
#include "illustrated-layout.h"
#ifdef NEXT_NARROW_FONT
extern const uint8_t font_4x8_default[];
#define STATUS_FONT font_4x8_default
#else
extern const uint8_t font_8x8_clairsys[];
#define STATUS_FONT font_8x8_clairsys
#endif
#define STATUS_BITMAP (0x4000 + (ACTIVE_STATUS_ROW & 24) * 256 + (ACTIVE_STATUS_ROW & 7) * 32)
#define STATUS_ATTRIBUTES (0x5800 + ACTIVE_STATUS_ROW * 32)
#define TEXT_ROWS ACTIVE_TEXT_ROWS
#define TEXT_COLUMNS CLOAK_TEXT_COLUMNS
#else
#define STATUS_FONT ((const uint8_t *)0x3d00)
#define STATUS_BITMAP 0x4000
#define STATUS_ATTRIBUTES 0x5800
#define TEXT_ROWS 23
#define TEXT_COLUMNS ROW_BYTES
#endif
#ifdef NEXT_BLACK_THEME
#define STATUS_COLOR 0x78
#define HIDDEN_STATUS_COLOR 0x07
#else
#define STATUS_COLOR 0x07
#define HIDDEN_STATUS_COLOR 0x38
#endif
static uint8_t status_height, status_x, status_y;
#ifdef NEXT_ILLUSTRATED_CLOAK
static uint8_t status_cells[TEXT_COLUMNS];
#endif

static void clear_status(void)
{
    uint8_t x, row;
    for (x = 0; x < ROW_BYTES; ++x) {
        for (row = 0; row < 8; ++row) {
            *((uint8_t *)STATUS_BITMAP + (uint16_t)row * 256 + x) = 0;
        }
        ((uint8_t *)STATUS_ATTRIBUTES)[x] = status_height ? STATUS_COLOR : HIDDEN_STATUS_COLOR;
    }
#ifdef NEXT_ILLUSTRATED_CLOAK
    for (x = 0; x < TEXT_COLUMNS; ++x) {
        status_cells[x] = ' ';
    }
#endif
    status_x = status_y = 0;
}

static void draw_status_cell(uint8_t ch, uint8_t column)
{
    const uint8_t *glyph;
    uint8_t row;
    if (ch < 32 || ch > 126) {
        ch = '?';
    }
    glyph = STATUS_FONT + (uint16_t)(ch - 32) * 8;
    for (row = 0; row < 8; ++row) {
#ifdef NEXT_NARROW_FONT
        uint8_t *pixel = (uint8_t *)STATUS_BITMAP + (uint16_t)row * 256 + (column >> 1);
        uint8_t mask = column & 1 ? 0x0f : 0xf0;
        *pixel = (*pixel & ~mask) | (glyph[row] & mask);
#else
        *((uint8_t *)STATUS_BITMAP + (uint16_t)row * 256 + column) = glyph[row];
#endif
    }
}

void cloak_status_char(uint8_t ch)
{
    if (ch == '\n') {
        status_x = 0;
        status_y = 1;
    } else if (status_height && !status_y && status_x < TEXT_COLUMNS) {
#ifdef NEXT_ILLUSTRATED_CLOAK
        status_cells[status_x++] = ch;
#else
        draw_status_cell(ch, status_x++);
#endif
    }
}

#ifdef NEXT_ILLUSTRATED_CLOAK
void cloak_status_refresh(void)
{
    uint8_t column;
    if (status_height) {
        for (column = 0; column < TEXT_COLUMNS; ++column) {
            draw_status_cell(status_cells[column], column);
        }
        for (column = 0; column < ROW_BYTES; ++column) {
            ((uint8_t *)STATUS_ATTRIBUTES)[column] = STATUS_COLOR;
        }
    }
}
#endif

uint8_t cloak_status_call(glui32 selector, glui32 count, glui32 *args, glui32 *result)
{
    *result = 0;
    switch (selector) {
    case 0x25: /* window_get_size */
        if (count != 3 || (args[0] != MAIN_WINDOW && args[0] != STATUS_WINDOW)) {
            return 0;
        }
        if (args[1]) {
            MemW4(args[1], TEXT_COLUMNS);
        }
        if (args[2]) {
            MemW4(args[2], args[0] == STATUS_WINDOW ? status_height : TEXT_ROWS);
        }
        return 1;
    case 0x26: /* window_set_arrangement */
        if (count != 4 || args[0] != PAIR_WINDOW
            || args[1] != (winmethod_Above | winmethod_Fixed)
            || args[2] > 1 || (args[3] && args[3] != STATUS_WINDOW)) {
            return 0;
        }
        status_height = (uint8_t)args[2];
        clear_status();
        return 1;
    case 0x29: /* window_get_parent */
        if (count != 1 || (args[0] != MAIN_WINDOW && args[0] != STATUS_WINDOW)) {
            return 0;
        }
        *result = PAIR_WINDOW;
        return 1;
    case 0x2a: /* window_clear */
        if (count != 1 || args[0] != STATUS_WINDOW) {
            return 0;
        }
        clear_status();
        return 1;
    case 0x2b: /* window_move_cursor */
        if (count != 3 || args[0] != STATUS_WINDOW) {
            return 0;
        }
        status_x = args[1] < TEXT_COLUMNS ? (uint8_t)args[1] : TEXT_COLUMNS;
        status_y = args[2] != 0;
        return 1;
    default:
        return 0;
    }
}

/* Uncached Glulx Huffman walk for literal Latin-1 leaves. */
void cloak_print_compressed(glui32 address, void (*emit)(uint8_t))
{
    glui32 root, node, text;
    uint8_t bits = 0, remaining = 0, type, ch;

    if (!stringtable) {
        fatal_error("Missing Glulx string table");
    }
    verify_address(stringtable, 12);
    root = Mem4(stringtable + 8);
    if (Mem1(root) != 0) {
        fatal_error("Unsupported Glulx string tree");
    }
    node = root;
    for (;;) {
        type = Mem1(node);
        switch (type) {
        case 0:
            if (!remaining) {
                bits = Mem1(address);
                ++address;
                remaining = 8;
            }
            verify_address(node, 9);
            node = Mem4(node + 1 + ((bits & 1) ? 4 : 0));
            bits >>= 1;
            --remaining;
            break;
        case 1:
            return;
        case 2:
            emit(Mem1(node + 1));
            node = root;
            break;
        case 3:
            text = node + 1;
            while ((ch = Mem1(text)) != 0) {
                emit(ch);
                ++text;
            }
            node = root;
            break;
        default:
            fatal_error_i("Unsupported string leaf", type);
        }
    }
}
