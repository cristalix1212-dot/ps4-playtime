#include "gfx.h"
#include "font8x8.h"
#include "vlog.h"

#include <orbis/VideoOut.h>
#include <orbis/_types/video.h>
#include <orbis/libkernel.h>
#include <stddef.h>
#include <string.h>

#define FB_BYTES ((size_t)GFX_WIDTH * GFX_HEIGHT * 4u)
#define FB_ALIGN 0x200000u

uint32_t gfx_rgb(uint8_t r, uint8_t g, uint8_t b)
{
    return 0x80000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
}

int gfx_init(pt_gfx *g)
{
    OrbisVideoOutBufferAttribute attr;
    int rc;

    VLOG("gfx_init start\n");
    if (!g)
        return -1;
    memset(g, 0, sizeof(*g));
    g->video = -1;

    g->video = sceVideoOutOpen(ORBIS_VIDEO_USER_MAIN, ORBIS_VIDEO_OUT_BUS_MAIN, 0, NULL);
    VLOG("video open=%x\n", g->video);
    if (g->video < 0)
        return -1;

    /* sceKernelAllocateDirectMemory requires len to be a multiple of the
     * requested alignment.  FB_BYTES*2 is only 64 KiB aligned, so round it up
     * to the 2 MiB direct-memory alignment. */
    g->mem_size = (FB_BYTES * 2u + FB_ALIGN - 1u) & ~(size_t)(FB_ALIGN - 1u);
    rc = sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), g->mem_size,
                                       FB_ALIGN, 3, &g->mem_off);
    VLOG("dmem alloc=%x off=%llx\n", rc,
                          (unsigned long long)g->mem_off);
    if (rc < 0)
        goto fail;
    rc = sceKernelMapDirectMemory(&g->mem, g->mem_size, 0x33, 0, g->mem_off, FB_ALIGN);
    VLOG("dmem map=%x ptr=%p\n", rc, g->mem);
    if (rc < 0)
        goto fail_release;

    g->buffers[0] = (uint32_t *)g->mem;
    g->buffers[1] = (uint32_t *)((uint8_t *)g->mem + FB_BYTES);

    sceVideoOutSetBufferAttribute(&attr, 0x80000000, 1, 0, GFX_WIDTH, GFX_HEIGHT, GFX_WIDTH);
    rc = sceVideoOutRegisterBuffers(g->video, 0, (void *const *)g->buffers, 2, &attr);
    VLOG("register buffers=%x\n", rc);
    if (rc < 0)
        goto fail_unmap;

    rc = sceKernelCreateEqueue(&g->equeue, "playtime flip");
    VLOG("equeue=%x\n", rc);
    if (rc < 0)
        goto fail_unregister;
    g->equeue_ok = 1;
    rc = sceVideoOutAddFlipEvent(g->equeue, g->video, NULL);
    VLOG("flip event=%x\n", rc);
    if (rc < 0)
        goto fail_equeue;

    sceVideoOutSetFlipRate(g->video, 0);
    gfx_clear(g, gfx_rgb(13, 17, 23));
    g->ready = 1;
    return 0;

fail_equeue:
    sceKernelDeleteEqueue(g->equeue);
    g->equeue_ok = 0;
fail_unregister:
    sceVideoOutUnregisterBuffers(g->video, 0);
fail_unmap:
    sceKernelMunmap(g->mem, g->mem_size);
    g->mem = NULL;
fail_release:
    sceKernelReleaseDirectMemory(g->mem_off, g->mem_size);
    g->mem_off = 0;
fail:
    if (g->video >= 0)
        sceVideoOutClose(g->video);
    g->video = -1;
    return -1;
}

void gfx_shutdown(pt_gfx *g)
{
    if (!g)
        return;
    if (g->equeue_ok)
        sceKernelDeleteEqueue(g->equeue);
    if (g->video >= 0)
    {
        if (g->mem)
            sceVideoOutUnregisterBuffers(g->video, 0);
        sceVideoOutClose(g->video);
    }
    if (g->mem)
        sceKernelMunmap(g->mem, g->mem_size);
    if (g->mem_off)
        sceKernelReleaseDirectMemory(g->mem_off, g->mem_size);
    memset(g, 0, sizeof(*g));
    g->video = -1;
}

void gfx_clear(pt_gfx *g, uint32_t color)
{
    uint32_t *fb;
    size_t i;
    if (!g || !g->ready)
        return;
    fb = g->buffers[g->active];
    for (i = 0; i < (size_t)GFX_WIDTH * GFX_HEIGHT; i++)
        fb[i] = color;
}

void gfx_rect(pt_gfx *g, int x, int y, int w, int h, uint32_t color)
{
    int yy, xx;
    uint32_t *fb;
    if (!g || !g->ready || w <= 0 || h <= 0)
        return;
    if (x < 0)
    {
        w += x;
        x = 0;
    }
    if (y < 0)
    {
        h += y;
        y = 0;
    }
    if (x + w > GFX_WIDTH)
        w = GFX_WIDTH - x;
    if (y + h > GFX_HEIGHT)
        h = GFX_HEIGHT - y;
    if (w <= 0 || h <= 0)
        return;

    fb = g->buffers[g->active];
    for (yy = y; yy < y + h; yy++)
    {
        uint32_t *row = fb + (size_t)yy * GFX_WIDTH + x;
        for (xx = 0; xx < w; xx++)
            row[xx] = color;
    }
}

static const uint8_t *glyph_for(uint32_t cp)
{
    if (cp >= 0x20 && cp <= 0x7e)
        return pt_font_ascii[cp - 0x20];
    if (cp >= 0x410 && cp <= 0x44f)
        return pt_font_cyrillic[cp - 0x410];
    if (cp == 0x401)
        return pt_font_cyrillic[64];
    if (cp == 0x451)
        return pt_font_cyrillic[65];
    return pt_font_ascii['?' - 0x20];
}

static int next_cp(const char **sp, uint32_t *cp)
{
    const uint8_t *s = (const uint8_t *)*sp;
    if (!*s)
        return 0;
    if (s[0] < 0x80)
    {
        *cp = s[0];
        *sp += 1;
        return 1;
    }
    if ((s[0] & 0xe0) == 0xc0 && s[1])
    {
        *cp = ((uint32_t)(s[0] & 0x1f) << 6) | (uint32_t)(s[1] & 0x3f);
        *sp += 2;
        return 1;
    }
    /* Viewer only needs Latin and Cyrillic; skip other sequences safely. */
    if ((s[0] & 0xf0) == 0xe0 && s[1] && s[2])
    {
        *cp = '?';
        *sp += 3;
        return 1;
    }
    if ((s[0] & 0xf8) == 0xf0 && s[1] && s[2] && s[3])
    {
        *cp = '?';
        *sp += 4;
        return 1;
    }
    *cp = '?';
    *sp += 1;
    return 1;
}

static void draw_glyph(pt_gfx *g, int x, int y, int scale, uint32_t color, const uint8_t *rows)
{
    int yy, xx, dy, dx;
    uint32_t *fb = g->buffers[g->active];
    for (yy = 0; yy < 8; yy++)
    {
        uint8_t bits = rows[yy];
        for (xx = 0; xx < 8; xx++)
        {
            if (!(bits & (1u << xx)))
                continue;
            for (dy = 0; dy < scale; dy++)
            {
                int py = y + yy * scale + dy;
                if (py < 0 || py >= GFX_HEIGHT)
                    continue;
                for (dx = 0; dx < scale; dx++)
                {
                    int px = x + xx * scale + dx;
                    if (px >= 0 && px < GFX_WIDTH)
                        fb[(size_t)py * GFX_WIDTH + px] = color;
                }
            }
        }
    }
}

void gfx_text_n(pt_gfx *g, int x, int y, int scale, uint32_t color, const char *utf8, int max_chars)
{
    const char *s = utf8;
    int count = 0;
    if (!g || !g->ready || !utf8 || scale <= 0)
        return;
    while (*s && (max_chars < 0 || count < max_chars))
    {
        uint32_t cp;
        if (!next_cp(&s, &cp))
            break;
        draw_glyph(g, x + count * 8 * scale, y, scale, color, glyph_for(cp));
        count++;
    }
}

void gfx_text(pt_gfx *g, int x, int y, int scale, uint32_t color, const char *utf8)
{
    gfx_text_n(g, x, y, scale, color, utf8, -1);
}

static int count_cp(const char *s, int max_chars)
{
    int n = 0;
    uint32_t cp;
    while (*s && (max_chars < 0 || n < max_chars) && next_cp(&s, &cp))
        n++;
    return n;
}

int gfx_text_width(const char *utf8, int scale)
{
    if (!utf8)
        return 0;
    return count_cp(utf8, -1) * 8 * scale;
}

int gfx_text_width_n(const char *utf8, int max_chars, int scale)
{
    if (!utf8)
        return 0;
    return count_cp(utf8, max_chars) * 8 * scale;
}

void gfx_flip(pt_gfx *g)
{
    OrbisKernelEvent evt;
    OrbisKernelUseconds timeout = 100000;
    int count = 0;
    int id;
    if (!g || !g->ready)
        return;
    id = ++g->frame_id;
    if (sceVideoOutSubmitFlip(g->video, g->active, ORBIS_VIDEO_OUT_FLIP_VSYNC, id) < 0)
        return;
    for (;;)
    {
        OrbisVideoOutFlipStatus st;
        if (sceVideoOutGetFlipStatus(g->video, &st) == 0 && st.flipArg == id)
            break;
        if (sceKernelWaitEqueue(g->equeue, &evt, 1, &count, &timeout) != 0)
            break;
    }
    g->active ^= 1;
}

