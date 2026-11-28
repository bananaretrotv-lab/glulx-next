#include "glulxe.h"
#include "next-ay.h"
#include <arch/zxn.h>
#include <intrinsic.h>
#include <string.h>
#include <z80.h>

enum {
    CHANNELS = 2, FIRST_CHANNEL = 8, AUDIO_PAGE = 144, PAGES_PER_CHANNEL = 30,
    PAGE_BYTES = 8192, BLOCK_BYTES = 256, DAC_PORT = 0xdf
};
#define SAMPLE_LIMIT (240000UL)
#define SAMPLE_WINDOW ((uint8_t *)0x2000)

typedef struct {
    uint32_t rock, number, frames, position, repeats;
    uint8_t allocated;
} SoundChannel;

static SoundChannel channels[CHANNELS];
/* DMA reads these even while the VM is using a different code or story bank. */
static uint8_t samples[2][BLOCK_BYTES];
static uint8_t queued[2], previous_peripheral;
uint8_t next_audio_active, next_audio_half;
extern uint8_t story_io_buffer[STORY_BLOCK_SIZE];
extern uint8_t next_open_sound(uint32_t number, uint32_t *length);
extern void next_audio_poll(void);

static uint8_t fill_block(uint8_t *target)
{
    uint8_t index, filled = 0;
    uint8_t saved = ZXN_READ_REG(REG_MMU1);
    uint8_t interrupts = z80_get_int_state();

    memset(target, 128, BLOCK_BYTES);
    intrinsic_di();
    for (index = 0; index < CHANNELS; ++index) {
        SoundChannel *channel = &channels[index];
        uint16_t written = 0;
        while (written < BLOCK_BYTES && channel->repeats) {
            uint16_t offset = (uint16_t)channel->position & (PAGE_BYTES - 1);
            uint16_t count = BLOCK_BYTES - written, i;
            uint32_t left = channel->frames - channel->position;
            const int8_t *source = (const int8_t *)SAMPLE_WINDOW + offset;
            if (count > PAGE_BYTES - offset) {
                count = PAGE_BYTES - offset;
            }
            if (count > left) {
                count = (uint16_t)left;
            }
            ZXN_WRITE_REG(REG_MMU1, AUDIO_PAGE + PAGES_PER_CHANNEL * index
                + (uint8_t)(channel->position >> 13));
            if (!filled) {
                for (i = 0; i < count; ++i) {
                    target[written + i] = (uint8_t)source[i] ^ 0x80;
                }
            } else {
                for (i = 0; i < count; ++i) {
                    int16_t mixed = (int16_t)target[written + i] + source[i];
                    target[written + i] = mixed < 0 ? 0 : mixed > 255 ? 255 : (uint8_t)mixed;
                }
            }
            written += count;
            channel->position += count;
            if (channel->position == channel->frames) {
                channel->position = 0;
                if (channel->repeats != 0xffffffffUL) {
                    --channel->repeats;
                }
            }
        }
        if (written) {
            filled = 1;
        }
    }
    ZXN_WRITE_REG(REG_MMU1, saved);
    z80_set_int_state(interrupts);
    return filled;
}

static void output_stop(void)
{
    if (next_audio_active) {
        IO_DMA = 0x83;
        z80_outp(DAC_PORT, 128);
        ZXN_WRITE_REG(REG_PERIPHERAL_3, previous_peripheral);
        next_audio_active = 0;
    }
}

static void output_start(void)
{
    static const uint8_t settings[] = {
        0x54, 0x02, 0x68, 0x22, 109, /* Incrementing RAM to fixed I/O, about 8 kHz. */
        0xcd, DAC_PORT, 0, 0xa2, /* Restart the 512-byte ring automatically. */
        0xbb, 0x04, 0xa7, /* Read only the high byte of the byte counter. */
        0xcf, 0x87
    };
    uint16_t address = (uint16_t)samples[0];
    uint8_t i;
    next_audio_half = 0;
    queued[0] = fill_block(samples[0]);
    queued[1] = fill_block(samples[1]);
    previous_peripheral = ZXN_READ_REG(REG_PERIPHERAL_3);
    ZXN_WRITE_REG(REG_PERIPHERAL_3, previous_peripheral | 8);
    IO_DMA = 0xc3;
    IO_DMA = 0x7d;
    IO_DMA = (uint8_t)address;
    IO_DMA = address >> 8;
    IO_DMA = (uint8_t)sizeof samples;
    IO_DMA = sizeof samples >> 8;
    for (i = 0; i < sizeof settings; ++i) {
        IO_DMA = settings[i];
    }
    next_audio_active = 1;
}

void standalone_sound_refill(uint8_t half)
{
    uint8_t free_half = half ^ 1;
    next_audio_half = half;
    queued[free_half] = fill_block(samples[free_half]);
    if (!queued[half] && !queued[free_half]) {
        output_stop();
    }
}

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint16_t)p[2] << 8) | p[3];
}

static uint32_t load_sample(uint8_t index, uint32_t number)
{
    static const uint8_t rate[] = {0x40, 0x0b, 0xfa, 0, 0, 0, 0, 0, 0, 0};
    uint8_t header[46], file, saved;
    uint32_t length, frames, position;
    file = next_open_sound(number, &length);
    if (file == 0xff) {
        return 0;
    }
    if (length < sizeof header || esx_f_read(file, header, sizeof header) != sizeof header
        || memcmp(header, "AIFFCOMM\0\0\0\x12\0\x01", 14) || header[18] || header[19] != 8
        || memcmp(header + 20, rate, sizeof rate) || memcmp(header + 30, "SSND", 4)
        || memcmp(header + 38, "\0\0\0\0\0\0\0\0", 8)) {
        esx_f_close(file);
        return 0;
    }
    frames = be32(header + 14);
    if (!frames || frames > SAMPLE_LIMIT || be32(header + 34) != frames + 8
        || length != sizeof header + frames + (frames & 1)) {
        esx_f_close(file);
        return 0;
    }
    saved = ZXN_READ_REG(REG_MMU1);
    for (position = 0; position < frames; position += STORY_BLOCK_SIZE) {
        uint32_t left = frames - position;
        uint16_t count = left < STORY_BLOCK_SIZE ? (uint16_t)left : STORY_BLOCK_SIZE;
        uint8_t interrupts;
        if (esx_f_read(file, story_io_buffer, count) != count) {
            frames = 0;
            break;
        }
        interrupts = z80_get_int_state();
        intrinsic_di();
        ZXN_WRITE_REG(REG_MMU1, AUDIO_PAGE + PAGES_PER_CHANNEL * index + (uint8_t)(position >> 13));
        memcpy(SAMPLE_WINDOW + ((uint16_t)position & (PAGE_BYTES - 1)), story_io_buffer, count);
        ZXN_WRITE_REG(REG_MMU1, saved);
        z80_set_int_state(interrupts);
        next_audio_poll();
    }
    esx_f_close(file);
    return frames;
}

void standalone_sound_stop(void)
{
    channels[0].repeats = channels[1].repeats = 0;
    output_stop();
    stop_ay_hook();
}

glui32 standalone_sound_glk(glui32 selector, glui32 count, glui32 *args)
{
    uint8_t index;
    SoundChannel *channel;
    if (selector == 0xf0 && count == 2) {
        if (args[0] && (args[0] < FIRST_CHANNEL || args[0] >= FIRST_CHANNEL + CHANNELS)) {
            return 0;
        }
        index = args[0] ? (uint8_t)(args[0] - FIRST_CHANNEL + 1) : 0;
        while (index < CHANNELS && !channels[index].allocated) {
            ++index;
        }
        if (args[1]) {
            uint32_t rock = index < CHANNELS ? channels[index].rock : 0;
            if (args[1] == 0xffffffffUL) {
                StkW4(stackptr, rock);
                stackptr += 4;
            } else {
                MemW4(args[1], rock);
            }
        }
        return index < CHANNELS ? FIRST_CHANNEL + index : 0;
    }
    if (selector == 0xf2 && count == 1) {
        for (index = 0; index < CHANNELS; ++index) {
            if (!channels[index].allocated) {
                channels[index].allocated = 1;
                channels[index].rock = args[0];
                return FIRST_CHANNEL + index;
            }
        }
        return 0;
    }
    if (!count || args[0] < FIRST_CHANNEL || args[0] >= FIRST_CHANNEL + CHANNELS) {
        return 0;
    }
    index = (uint8_t)(args[0] - FIRST_CHANNEL);
    channel = &channels[index];
    if (!channel->allocated) {
        return 0;
    }
    if (selector == 0xf1 && count == 1) {
        return channel->rock;
    }
    if ((selector == 0xf3 || selector == 0xfa) && count == 1) {
        channel->repeats = 0;
        stop_ay_hook();
        if (selector == 0xf3) {
            channel->allocated = 0;
            channel->frames = 0;
        }
        if (!channels[0].repeats && !channels[1].repeats) {
            output_stop();
        }
        return 0;
    }
    if ((selector == 0xf8 && count == 2) || (selector == 0xf9 && count == 4)) {
        uint32_t repeats = selector == 0xf8 ? 1 : args[2];
        channel->repeats = 0;
        if (!repeats || (selector == 0xf9 && args[3])) {
            return 0;
        }
        if (!channel->frames || channel->number != args[1]) {
            channel->frames = load_sample(index, args[1]);
            channel->number = args[1];
        }
        if (!channel->frames) {
            return args[1] == 1 && repeats == 1 && play_ay_hook();
        }
        channel->position = 0;
        channel->repeats = repeats;
        if (!next_audio_active) {
            output_start();
        }
        return 1;
    }
    return 0;
}
