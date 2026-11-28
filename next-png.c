#include "next-png.h"
#include "next-inflate.h"
#include "illustrated-layout.h"
#include <arch/zxn/esxdos.h>
#include <string.h>

enum { IMAGE_WIDTH = 256, RGB = 2, INDEXED = 3, RGBA = 6 };

static uint8_t file, buffer[256], palette[256], previous[IMAGE_WIDTH * 4], type[4], invalid;
static uint8_t color_type, components;
static uint16_t buffer_offset, buffer_length, colors;
static uint32_t remaining, chunk_left, crc;
extern void next_audio_poll(void);

static int16_t raw_byte(void)
{
    if (!remaining || invalid) {
        invalid = 1;
        return -1;
    }
    if (buffer_offset == buffer_length) {
        uint8_t remap = inflate_unmap_history();
        buffer_length = remaining < sizeof buffer ? (uint16_t)remaining : sizeof buffer;
        next_audio_poll();
        if (esx_f_read(file, buffer, buffer_length) != buffer_length) {
            invalid = 1;
            return -1;
        }
        buffer_offset = 0;
        if (remap) {
            inflate_map_history();
        }
    }
    --remaining;
    return buffer[buffer_offset++];
}

static uint32_t raw_u32(void)
{
    uint32_t value = 0;
    uint8_t i;
    for (i = 0; i < 4; ++i) {
        value = (value << 8) | (uint8_t)raw_byte();
    }
    return value;
}

static void update_crc(uint8_t value)
{
    static const uint32_t table[16] = {
        0x00000000UL,0x1db71064UL,0x3b6e20c8UL,0x26d930acUL,
        0x76dc4190UL,0x6b6b51f4UL,0x4db26158UL,0x5005713cUL,
        0xedb88320UL,0xf00f9344UL,0xd6d6a3e8UL,0xcb61b38cUL,
        0x9b64c2b0UL,0x86d3d2d4UL,0xa00ae278UL,0xbdbdf21cUL
    };
    crc ^= value;
    crc = (crc >> 4) ^ table[(uint8_t)crc & 15];
    crc = (crc >> 4) ^ table[(uint8_t)crc & 15];
}

static uint8_t chunk_begin(void)
{
    uint8_t i;
    if (remaining < 12) {
        return 0;
    }
    chunk_left = raw_u32();
    crc = 0xffffffffUL;
    for (i = 0; i < sizeof type; ++i) {
        type[i] = (uint8_t)raw_byte();
        update_crc(type[i]);
    }
    return !invalid && chunk_left <= remaining - 4;
}

static int16_t chunk_byte(void)
{
    int16_t value;
    if (!chunk_left) {
        return -1;
    }
    value = raw_byte();
    if (value >= 0) {
        --chunk_left;
        update_crc((uint8_t)value);
    }
    return value;
}

static uint8_t chunk_end(void)
{
    uint32_t expected;
    if (chunk_left) {
        return 0;
    }
    expected = raw_u32();
    return !invalid && expected == (crc ^ 0xffffffffUL);
}

static uint8_t skip_ancillary(void)
{
    if (!(type[0] & 32)) {
        return 0;
    }
    while (chunk_left) {
        if (chunk_byte() < 0) {
            return 0;
        }
    }
    return chunk_end();
}

static int16_t idat_byte(void)
{
    while (!chunk_left) {
        if (!chunk_end() || !chunk_begin() || memcmp(type, "IDAT", 4)) {
            return -1;
        }
    }
    return chunk_byte();
}

static uint8_t rgb332(uint8_t red, uint8_t green, uint8_t blue)
{
    uint8_t index = (red & 224) | ((green & 224) >> 3) | (blue >> 6);
    return index == 0xe3 ? 0xe2 : index;
}

static uint8_t read_palette(void)
{
    uint16_t i;
    if (colors || !chunk_left || chunk_left > 768 || chunk_left % 3) {
        return 0;
    }
    colors = (uint16_t)chunk_left / 3;
    for (i = 0; i < colors; ++i) {
        uint8_t red = (uint8_t)chunk_byte();
        uint8_t green = (uint8_t)chunk_byte();
        uint8_t blue = (uint8_t)chunk_byte();
        palette[i] = rgb332(red, green, blue);
    }
    return chunk_end();
}

static uint8_t read_transparency(void)
{
    uint16_t i = 0;
    if (!colors || !chunk_left || chunk_left > colors) {
        return 0;
    }
    while (chunk_left) {
        int16_t alpha = chunk_byte();
        if (alpha == 0) {
            palette[i] = 0xe3;
        } else if (alpha != 255) {
            return 0;
        }
        ++i;
    }
    return chunk_end();
}

uint8_t banked_png_begin(uint8_t input, uint32_t length)
{
    static const uint8_t signature[] = {137,80,78,71,13,10,26,10};
    static const uint8_t format[] = {0,0,1,0,0,0,0,CLOAK_PICTURE_HEIGHT,8};
    uint8_t i, has_transparency = 0;
    if (length < 64 || length > 131072UL) {
        return 0;
    }
    file = input;
    remaining = length;
    invalid = 0;
    buffer_offset = buffer_length = colors = 0;
    memset(previous, 0, sizeof previous);
    for (i = 0; i < sizeof signature; ++i) {
        if (raw_byte() != signature[i]) {
            return 0;
        }
    }
    if (!chunk_begin() || memcmp(type, "IHDR", 4) || chunk_left != 13) {
        return 0;
    }
    for (i = 0; i < sizeof format; ++i) {
        if (chunk_byte() != format[i]) {
            return 0;
        }
    }
    color_type = (uint8_t)chunk_byte();
    switch (color_type) {
    case INDEXED: components = 1; break;
    case RGB: components = 3; break;
    case RGBA: components = 4; break;
    default: return 0;
    }
    if (chunk_byte() || chunk_byte() || chunk_byte() || !chunk_end()) {
        return 0;
    }
    while (chunk_begin()) {
        if (!memcmp(type, "IDAT", 4)) {
            return (color_type != INDEXED || colors)
                && inflate_begin(idat_byte, (1UL + IMAGE_WIDTH * components) * CLOAK_PICTURE_HEIGHT);
        }
        if (!memcmp(type, "PLTE", 4)) {
            if (!read_palette()) {
                return 0;
            }
        } else if (!memcmp(type, "tRNS", 4)) {
            if (color_type != INDEXED || has_transparency || !read_transparency()) {
                return 0;
            }
            has_transparency = 1;
        } else if (!skip_ancillary()) {
            return 0;
        }
    }
    return 0;
}

static uint8_t paeth(uint8_t left, uint8_t up, uint8_t up_left)
{
    int16_t dl = (int16_t)up - up_left;
    int16_t du = (int16_t)left - up_left;
    int16_t dul = dl + du;
    dl = dl < 0 ? -dl : dl;
    du = du < 0 ? -du : du;
    dul = dul < 0 ? -dul : dul;
    if (dl <= du && dl <= dul) {
        return left;
    }
    return du <= dul ? up : up_left;
}

uint8_t banked_png_row(uint8_t *pixels)
{
    int16_t filter;
    uint16_t x;
    uint8_t left[4] = {0,0,0,0}, up_left[4] = {0,0,0,0};
    uint8_t *previous_component = previous;
    inflate_map_history();
    filter = inflate_next();
    if (filter < 0 || filter > 4) {
        goto failure;
    }
    for (x = 0; x < IMAGE_WIDTH; ++x) {
        uint8_t component;
        for (component = 0; component < components; ++component) {
            int16_t raw = inflate_next();
            uint8_t up = *previous_component;
            if (raw < 0) {
                goto failure;
            }
            switch (filter) {
            case 1: raw += left[component]; break;
            case 2: raw += up; break;
            case 3: raw += ((uint16_t)left[component] + up) >> 1; break;
            case 4: raw += paeth(left[component], up, up_left[component]); break;
            }
            *previous_component++ = left[component] = (uint8_t)raw;
            up_left[component] = up;
        }
        if (color_type == INDEXED) {
            if (left[0] >= colors) {
                goto failure;
            }
            pixels[x] = palette[left[0]];
        } else if (color_type == RGBA && left[3] != 255) {
            if (left[3]) {
                goto failure;
            }
            pixels[x] = 0xe3;
        } else {
            pixels[x] = rgb332(left[0], left[1], left[2]);
        }
        if ((x & 31) == 31 && x != IMAGE_WIDTH - 1) {
            inflate_unmap_history();
            next_audio_poll();
            inflate_map_history();
        }
    }
    inflate_unmap_history();
    return 1;
failure:
    inflate_unmap_history();
    return 0;
}

uint8_t banked_png_end(void)
{
    uint8_t still_idat = 1;
    if (!inflate_end() || !chunk_end()) {
        return 0;
    }
    while (chunk_begin()) {
        if (!memcmp(type, "IEND", 4)) {
            return chunk_end() && !remaining;
        }
        if (still_idat && !memcmp(type, "IDAT", 4)) {
            if (!chunk_end()) {
                return 0;
            }
        } else {
            still_idat = 0;
            if (!skip_ancillary()) {
                return 0;
            }
        }
    }
    return 0;
}
