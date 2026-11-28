#ifndef PT_GFX_H
#define PT_GFX_H

#include <stdint.h>
#include <sys/types.h>
#include <orbis/_types/kernel.h>

#define GFX_WIDTH  1920
#define GFX_HEIGHT 1080

typedef struct pt_gfx
{
    int video;
    OrbisKernelEqueue equeue;
    int equeue_ok;
    int active;
    int frame_id;
    int ready;
    void *mem;
    off_t mem_off;
    size_t mem_size;
    uint32_t *buffers[2];
} pt_gfx;

uint32_t gfx_rgb(uint8_t r, uint8_t g, uint8_t b);
int gfx_init(pt_gfx *g);
void gfx_shutdown(pt_gfx *g);
void gfx_clear(pt_gfx *g, uint32_t color);
void gfx_rect(pt_gfx *g, int x, int y, int w, int h, uint32_t color);
void gfx_text(pt_gfx *g, int x, int y, int scale, uint32_t color, const char *utf8);
void gfx_text_n(pt_gfx *g, int x, int y, int scale, uint32_t color, const char *utf8, int max_chars);
int gfx_text_width(const char *utf8, int scale);
int gfx_text_width_n(const char *utf8, int max_chars, int scale);
void gfx_flip(pt_gfx *g);

#endif
