/*
 * util.c - diagnostics, fatal errors and whole-file loading.
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "platform.h"
#include "rnc.h"
#include "util.h"

static int s_debug = -1;

void slv_log(const char *format, ...)
{
    va_list args;

    if (s_debug < 0) {
        const char *env = getenv("SLV_DEBUG");

        s_debug = env != NULL && env[0] != 0 && env[0] != '0';
    }
    if (!s_debug) {
        return;
    }
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
}

void slv_fatal(const char *format, ...)
{
    char message[1024];
    va_list args;

    va_start(args, format);
    vsnprintf(message, sizeof(message), format, args);
    va_end(args);
    fprintf(stderr, "silver: %s\n", message);
    platform_error_box("Silver", message);
    exit(1);
}

int slv_same_name(const char *a, const char *b)
{
    for (;; a++, b++) {
        int x = *a >= 'a' && *a <= 'z' ? *a - 'a' + 'A' : *a;
        int y = *b >= 'a' && *b <= 'z' ? *b - 'a' + 'A' : *b;

        if (x != y) {
            return 0;
        }
        if (x == 0) {
            return 1;
        }
    }
}

void *slv_alloc(size_t size)
{
    void *p = calloc(1, size ? size : 1);

    if (p == NULL) {
        slv_fatal("out of memory (%lu bytes)", (unsigned long)size);
    }
    return p;
}

u8 *slv_load_sound(const char *name, size_t *size)
{
    char ogg[1024];
    u8 *file = slv_load_file(name, size);
    size_t n = strlen(name);

    if (file != NULL || n < 4 || n >= sizeof(ogg) || name[n - 4] != '.') {
        return file;
    }
    memcpy(ogg, name, n - 3);
    memcpy(ogg + n - 3, "ogg", 4);
    return slv_load_file(ogg, size);
}

u8 *slv_load_file(const char *name, size_t *size_out)
{
    char path[1024];
    FILE *f;
    long size;
    u8 *data;

    if (!platform_find_data_file(name, path, sizeof(path))) {
        slv_log("not found: %s\n", name);
        return NULL;
    }
    f = fopen(path, "rb");
    if (f == NULL) {
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    data = slv_alloc((size_t)size);
    if (fread(data, 1, (size_t)size, f) != (size_t)size) {
        fclose(f);
        free(data);
        return NULL;
    }
    fclose(f);
    slv_log("loaded %s (%ld bytes)\n", path, size);

    if (rnc_is_packed(data, (size_t)size)) {
        u32 unpacked_size = rnc_unpacked_size(data, (size_t)size);
        u8 *unpacked = slv_alloc(unpacked_size);

        if (!rnc_unpack(data, (size_t)size, unpacked)) {
            slv_log("damaged RNC data: %s\n", path);
            free(unpacked);
            free(data);
            return NULL;
        }
        free(data);
        data = unpacked;
        size = (long)unpacked_size;
    }
    *size_out = (size_t)size;
    return data;
}

int slv_write_ppm(const char *path, const u8 *pixels, int width, int height, int pitch,
                  const u8 *palette)
{
    FILE *f = fopen(path, "wb");
    u8 *row;
    int x, y;

    if (f == NULL) {
        return 0;
    }
    row = slv_alloc((size_t)width * 3);
    fprintf(f, "P6\n%d %d\n255\n", width, height);
    for (y = 0; y < height; y++) {
        const u8 *src = pixels + (size_t)y * pitch;

        for (x = 0; x < width; x++) {
            memcpy(row + x * 3, palette + src[x] * 3, 3);
        }
        fwrite(row, 3, (size_t)width, f);
    }
    free(row);
    return fclose(f) == 0;
}
