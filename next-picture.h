#ifndef NEXT_PICTURE_H
#define NEXT_PICTURE_H

#include <stdint.h>

void picture_init(void);
uint8_t picture_draw(const char *name);
#ifdef NEXT_STANDALONE_BLORB
uint8_t picture_draw_png(uint32_t number);
uint8_t picture_png_info(uint32_t number);
void picture_toggle(void);
#endif
void picture_hide(void);
void picture_close(void);
void next_finish_pictures(void);

#endif
