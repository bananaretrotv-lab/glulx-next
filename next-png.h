#ifndef NEXT_PNG_H
#define NEXT_PNG_H

#include <stdint.h>

uint8_t next_png_begin(uint8_t file, uint32_t length);
uint8_t next_png_row(uint8_t *pixels);
uint8_t next_png_end(void);

uint8_t banked_png_begin(uint8_t file, uint32_t length);
uint8_t banked_png_row(uint8_t *pixels);
uint8_t banked_png_end(void);

#endif
