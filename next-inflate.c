#include "next-inflate.h"
#include <arch/zxn.h>
#include <intrinsic.h>
#include <string.h>
#include <z80.h>

/* Canonical Huffman trees and length/distance codes follow RFC 1951. */
enum { BLOCK_HEADER, BLOCK_STORED, BLOCK_HUFFMAN, MAX_CODE_BITS = 15, HISTORY_MASK = 32767 };
/* Four expansion pages above the two audio caches. */
enum { HISTORY_PAGE = 204, PAGE_MASK = 8191 };
typedef struct {
    uint16_t counts[MAX_CODE_BITS + 1];
    uint16_t *symbols;
} HuffmanTree;

static HuffmanTree literal_tree, distance_tree, code_tree;
static uint16_t literal_symbols[288], distance_symbols[32], code_symbols[19];
static uint8_t lengths[288 + 32];
static int16_t (*read_input)(void);
static uint8_t bit_byte, bit_count, block_type, final_block, invalid;
static uint16_t window_size, pending, distance, adler_a, adler_b;
static uint32_t produced, output_limit;
static uint8_t history_open, history_saved_page, history_page, history_interrupts;

void inflate_map_history(void)
{
    history_interrupts = z80_get_int_state();
    intrinsic_di();
    history_saved_page = history_page = ZXN_READ_REG(REG_MMU1);
    history_open = 1;
}

uint8_t inflate_unmap_history(void)
{
    if (!history_open) {
        return 0;
    }
    if (history_page != history_saved_page) {
        ZXN_WRITE_REG(REG_MMU1, history_saved_page);
    }
    history_open = 0;
    z80_set_int_state(history_interrupts);
    return 1;
}

static uint8_t *history_address(uint16_t position)
{
    uint8_t page = HISTORY_PAGE + ((position & HISTORY_MASK) >> 13);
    if (page != history_page) {
        ZXN_WRITE_REG(REG_MMU1, page);
        history_page = page;
    }
    return (uint8_t *)0x2000 + (position & PAGE_MASK);
}

static uint8_t read_byte(void)
{
    int16_t value = read_input();
    if (value < 0) {
        invalid = 1;
        return 0;
    }
    return (uint8_t)value;
}

static uint8_t read_bit(void)
{
    uint8_t bit;
    if (!bit_count) {
        bit_byte = read_byte();
        bit_count = 8;
    }
    bit = bit_byte & 1;
    bit_byte >>= 1;
    --bit_count;
    return bit;
}

static uint16_t read_bits(uint8_t count)
{
    uint16_t value = 0, mask = 1;
    while (count--) {
        if (read_bit()) {
            value |= mask;
        }
        mask <<= 1;
    }
    return value;
}

static uint16_t read_le16(void)
{
    uint16_t value = read_byte();
    return value | ((uint16_t)read_byte() << 8);
}

static uint16_t read_be16(void)
{
    uint16_t value = (uint16_t)read_byte() << 8;
    return value | read_byte();
}

static uint8_t build_tree(HuffmanTree *tree, const uint8_t *sizes, uint16_t size)
{
    uint16_t offsets[MAX_CODE_BITS + 1], slots = 1, offset = 0, i;
    uint8_t bits;
    memset(tree->counts, 0, sizeof tree->counts);
    for (i = 0; i < size; ++i) {
        ++tree->counts[sizes[i]];
    }
    for (bits = 1; bits <= MAX_CODE_BITS; ++bits) {
        slots <<= 1;
        if (slots < tree->counts[bits]) {
            return 0;
        }
        slots -= tree->counts[bits];
        offsets[bits] = offset;
        offset += tree->counts[bits];
    }
    for (i = 0; i < size; ++i) {
        if (sizes[i]) {
            tree->symbols[offsets[sizes[i]]++] = i;
        }
    }
    return 1;
}

static int16_t decode_symbol(const HuffmanTree *tree)
{
    uint16_t code = 0, offset = 0;
    uint8_t bits;
    for (bits = 1; bits <= MAX_CODE_BITS; ++bits) {
        uint16_t count = tree->counts[bits];
        code = (code << 1) | read_bit();
        if (invalid) {
            break;
        }
        if (code < count) {
            return (int16_t)tree->symbols[offset + code];
        }
        code -= count;
        offset += count;
    }
    return INFLATE_ERROR;
}

static uint8_t build_fixed(void)
{
    memset(lengths, 8, 144);
    memset(lengths + 144, 9, 112);
    memset(lengths + 256, 7, 24);
    memset(lengths + 280, 8, 8);
    memset(lengths + 288, 5, 32);
    return build_tree(&literal_tree, lengths, 288) && build_tree(&distance_tree, lengths + 288, 32);
}

static uint8_t build_dynamic(void)
{
    static const uint8_t order[] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
    uint16_t literals = 257 + read_bits(5);
    uint16_t distances = 1 + read_bits(5);
    uint16_t total = literals + distances, used = 0;
    uint8_t codes = 4 + (uint8_t)read_bits(4), i;
    if (invalid || literals > 286) {
        return 0;
    }
    memset(lengths, 0, sizeof order);
    for (i = 0; i < codes; ++i) {
        lengths[order[i]] = (uint8_t)read_bits(3);
    }
    if (invalid || !build_tree(&code_tree, lengths, sizeof order)) {
        return 0;
    }
    while (used < total) {
        int16_t symbol = decode_symbol(&code_tree);
        uint16_t count = 1;
        uint8_t length = 0;
        if (symbol < 0) {
            return 0;
        }
        if (symbol < 16) {
            length = (uint8_t)symbol;
        } else if (symbol == 16) {
            if (!used) {
                return 0;
            }
            length = lengths[used - 1];
            count = 3 + read_bits(2);
        } else if (symbol == 17) {
            count = 3 + read_bits(3);
        } else {
            count = 11 + read_bits(7);
        }
        if (invalid || count > total - used) {
            return 0;
        }
        memset(lengths + used, length, count);
        used += count;
    }
    return lengths[256] && build_tree(&literal_tree, lengths, literals)
        && build_tree(&distance_tree, lengths + literals, distances);
}

static uint8_t start_block(void)
{
    uint8_t kind;
    final_block = read_bit();
    kind = (uint8_t)read_bits(2);
    if (invalid || kind == 3) {
        return 0;
    }
    if (!kind) {
        uint16_t complement;
        bit_count = 0;
        pending = read_le16();
        complement = read_le16();
        block_type = BLOCK_STORED;
        return !invalid && (uint16_t)(pending ^ complement) == 0xffffu;
    }
    block_type = BLOCK_HUFFMAN;
    return kind == 1 ? build_fixed() : build_dynamic();
}

static uint8_t start_match(uint16_t symbol)
{
    static const uint16_t length_base[] = {
        3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258
    };
    static const uint16_t distance_base[] = {
        1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,
        2049,3073,4097,6145,8193,12289,16385,24577
    };
    uint8_t length_index = (uint8_t)(symbol - 257), extra;
    int16_t distance_index;
    if (length_index >= sizeof length_base / sizeof length_base[0]) {
        return 0;
    }
    extra = length_index < 8 || length_index == 28 ? 0 : (length_index >> 2) - 1;
    pending = length_base[length_index] + read_bits(extra);
    distance_index = decode_symbol(&distance_tree);
    if (distance_index < 0 || distance_index >= 30) {
        return 0;
    }
    extra = distance_index < 4 ? 0 : ((uint8_t)distance_index >> 1) - 1;
    distance = distance_base[distance_index] + read_bits(extra);
    return !invalid && distance <= produced && distance <= window_size;
}

uint8_t inflate_begin(int16_t (*input)(void), uint32_t limit)
{
    uint8_t cmf, flags;
    read_input = input;
    invalid = bit_count = final_block = 0;
    block_type = BLOCK_HEADER;
    pending = adler_b = 0;
    produced = 0;
    adler_a = 1;
    output_limit = limit;
    literal_tree.symbols = literal_symbols;
    distance_tree.symbols = distance_symbols;
    code_tree.symbols = code_symbols;
    cmf = read_byte();
    flags = read_byte();
    if (invalid || (cmf & 15) != 8 || (cmf >> 4) > 7 || (flags & 32)
        || (((uint16_t)cmf << 8) | flags) % 31) {
        return 0;
    }
    window_size = 1u << ((cmf >> 4) + 8);
    return 1;
}

int16_t inflate_next(void)
{
    int16_t value;
    for (;;) {
        if (invalid) {
            return INFLATE_ERROR;
        }
        if (block_type == BLOCK_HEADER) {
            if (final_block) {
                return INFLATE_END;
            }
            if (!start_block()) {
                return INFLATE_ERROR;
            }
        } else if (pending) {
            if (produced >= output_limit) {
                return INFLATE_ERROR;
            }
            value = block_type == BLOCK_STORED ? read_byte()
                : *history_address((uint16_t)produced - distance);
            --pending;
            break;
        } else if (block_type == BLOCK_STORED) {
            block_type = BLOCK_HEADER;
        } else {
            value = decode_symbol(&literal_tree);
            if (value < 0) {
                return INFLATE_ERROR;
            }
            if (value < 256) {
                break;
            }
            if (value == 256) {
                block_type = BLOCK_HEADER;
            } else if (!start_match((uint16_t)value)) {
                return INFLATE_ERROR;
            }
        }
    }
    if (invalid || produced >= output_limit) {
        return INFLATE_ERROR;
    }
    *history_address((uint16_t)produced) = (uint8_t)value;
    ++produced;
    /* Modulo 65521, accounting for 16-bit overflow without a long divide. */
    adler_a += (uint16_t)value;
    if (adler_a < (uint16_t)value || adler_a >= 65521u) {
        adler_a += 15u;
    }
    adler_b += adler_a;
    if (adler_b < adler_a || adler_b >= 65521u) {
        adler_b += 15u;
    }
    return value;
}

uint8_t inflate_end(void)
{
    uint16_t actual_b, actual_a;
    if (produced != output_limit || inflate_next() != INFLATE_END) {
        return 0;
    }
    actual_b = read_be16();
    actual_a = read_be16();
    return !invalid && adler_a == actual_a && adler_b == actual_b;
}
