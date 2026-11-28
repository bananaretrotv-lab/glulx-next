#ifndef NEXT_AY_H
#define NEXT_AY_H

#include <arch/zxn/esxdos.h>
#include <z80.h>

static uint8_t sound_started, saved_mixer;

static void ay_write(uint8_t reg, uint8_t value)
{
    z80_outp(0xfffd, reg);
    z80_outp(0xbffd, value);
}

static void stop_ay_hook(void)
{
    if (sound_started) {
        ay_write(8, 0);
        ay_write(7, saved_mixer);
        sound_started = 0;
    }
}

static uint8_t play_ay_hook(void)
{
    uint8_t cue[4];
    uint8_t file = esx_f_open("HOOK.AY", ESX_MODE_READ | ESX_MODE_OPEN_EXIST);
    uint16_t length;
    if (file == 0xff) {
        return 0;
    }
    length = esx_f_read(file, cue, sizeof cue);
    esx_f_close(file);
    if (length != sizeof cue || cue[1] > 15 || !(cue[0] | cue[1])
        || !(cue[2] | cue[3])) {
        return 0;
    }
    if (!sound_started) {
        z80_outp(0xfffd, 7);
        saved_mixer = z80_inp(0xfffd);
        sound_started = 1;
    }
    ay_write(8, 0);
    ay_write(7, (saved_mixer | 8) & ~1);
    ay_write(0, cue[0]);
    ay_write(1, cue[1]);
    ay_write(11, cue[2]);
    ay_write(12, cue[3]);
    ay_write(13, 0); /* Falling envelope, once, then silence. */
    ay_write(8, 16);
    return 1;
}

#endif
