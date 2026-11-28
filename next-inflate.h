#ifndef NEXT_INFLATE_H
#define NEXT_INFLATE_H

#include <stdint.h>

enum { INFLATE_ERROR = -1, INFLATE_END = -2 };
uint8_t inflate_begin(int16_t (*input)(void), uint32_t output_limit);
int16_t inflate_next(void);
uint8_t inflate_end(void);
void inflate_map_history(void);
uint8_t inflate_unmap_history(void);

#endif
