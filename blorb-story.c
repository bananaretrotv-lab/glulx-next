#include "blorb-story.h"
#include <arch/zxn/esxdos.h>
#include <string.h>

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16)
        | ((uint32_t)p[2] << 8) | p[3];
}

static uint8_t read_at(uint8_t file, uint32_t pos, uint8_t *data, uint16_t size)
{
    return esx_f_seek(file, pos, ESX_SEEK_SET) == pos
        && esx_f_read(file, data, size) == size;
}

static uint8_t chunk_fits(uint32_t size, uint32_t remaining)
{
    return size <= remaining && (size & 1) <= remaining - size;
}

static uint32_t find_resource(uint8_t file, uint32_t end, const char *usage, uint32_t number)
{
    uint8_t data[12];
    uint32_t size, entries;
    /* Blorb requires the resource index at the start of FORM IFRS. */
    if (end < 24 || !read_at(file, 12, data, sizeof data) || memcmp(data, "RIdx", 4)) {
        return 0;
    }
    size = be32(data + 4);
    entries = be32(data + 8);
    if (size < 4 || size > end - 20 || (size - 4) % 12 || entries != (size - 4) / 12) {
        return 0;
    }
    while (entries--) {
        if (esx_f_read(file, data, sizeof data) != sizeof data) {
            break;
        }
        if (!memcmp(data, usage, 4) && be32(data + 4) == number) {
            uint32_t offset = be32(data + 8);
            return offset >= 20 + size && !(offset & 1) && offset <= end - 8
                ? offset : 0;
        }
    }
    return 0;
}

uint8_t blorb_open_story(const char *path, uint32_t *length, char *metadata,
    uint16_t metadata_capacity)
{
    uint8_t file = esx_f_open(path, ESX_MODE_READ | ESX_MODE_OPEN_EXIST);
    uint8_t data[12];
    uint32_t start = 0, size;
    struct esx_stat details;
    if (metadata_capacity) {
        metadata[0] = 0;
    }
    if (file == 0xff) {
        return file;
    }
    if (esx_f_fstat(file, &details) != 0
        || esx_f_read(file, data, sizeof data) != sizeof data) {
        goto invalid;
    }
    if (!memcmp(data, "Glul", 4)) {
        size = details.size;
    } else if (!memcmp(data, "FORM", 4) && !memcmp(data + 8, "IFRS", 4)) {
        uint32_t end = be32(data + 4), pos = 12, index;
        if (end < 4 || details.size < 12 || end > details.size - 8) {
            goto invalid;
        }
        end += 8;
        index = find_resource(file, end, "Exec", 0);
        if (!index || !read_at(file, index, data, 8) || memcmp(data, "GLUL", 4)) {
            goto invalid;
        }
        start = index + 8;
        size = be32(data + 4);
        if (!chunk_fits(size, end - start)) {
            goto invalid;
        }
        while (metadata_capacity && end - pos >= 8) {
            uint32_t chunk;
            if (!read_at(file, pos, data, 8)) {
                goto invalid;
            }
            chunk = be32(data + 4);
            pos += 8;
            if (!chunk_fits(chunk, end - pos)) {
                goto invalid;
            }
            if (!memcmp(data, "IFmd", 4)) {
                uint16_t bytes = chunk < metadata_capacity - 1
                    ? (uint16_t)chunk : metadata_capacity - 1;
                if (esx_f_read(file, metadata, bytes) == bytes) {
                    metadata[bytes] = 0;
                }
                break;
            }
            pos += chunk + (chunk & 1);
        }
    } else {
        goto invalid;
    }
    if (size >= 36 && esx_f_seek(file, start, ESX_SEEK_SET) == start) {
        *length = size;
        return file;
    }
invalid:
    esx_f_close(file);
    return 0xff;
}

#ifdef NEXT_STANDALONE_BLORB
uint8_t blorb_open_resource(const char *path, const char *usage, uint32_t number,
    const char *type, uint32_t *length)
{
    uint8_t file = esx_f_open(path, ESX_MODE_READ | ESX_MODE_OPEN_EXIST);
    uint8_t header[12];
    struct esx_stat details;
    uint32_t end, offset;
    if (file == 0xff) {
        return file;
    }
    if (!read_at(file, 0, header, sizeof header) || memcmp(header, "FORM", 4)
        || memcmp(header + 8, "IFRS", 4) || esx_f_fstat(file, &details) != 0
        || details.size < 12) {
        goto invalid_resource;
    }
    end = be32(header + 4);
    if (end < 4 || end > details.size - 8) {
        goto invalid_resource;
    }
    end += 8;
    offset = find_resource(file, end, usage, number);
    if (!offset || !read_at(file, offset, header, 8) || memcmp(header, type, 4)) {
        goto invalid_resource;
    }
    *length = be32(header + 4);
    if (chunk_fits(*length, end - offset - 8)) {
        return file;
    }
invalid_resource:
    esx_f_close(file);
    return 0xff;
}
#endif
