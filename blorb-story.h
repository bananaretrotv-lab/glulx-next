#ifndef BLORB_STORY_H
#define BLORB_STORY_H

#include <stdint.h>

/* Return an open handle positioned at the executable, or 0xff on failure. */
uint8_t blorb_open_story(const char *path, uint32_t *length, char *metadata,
    uint16_t metadata_capacity);
uint8_t blorb_open_resource(const char *path, const char *usage, uint32_t number,
    const char *type, uint32_t *length);

#endif
