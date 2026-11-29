/*
 * OrbisPlaytime viewer.
 *
 * A deliberately small 2D app: one static screen, direct VideoOut buffers and
 * the 8x8 font from font8x8.h.  The game process/plugin never links any of
 * this; the viewer is only opened after a session.
 */
#include "gfx.h"
#include "install.h"
#include "pt_format.h"
#include "libjbc.h"
#include "pt_platform.h"
#include "pt_recover.h"
#include "ui.h"
#include "vlog.h"

#include <string.h>
#include <unistd.h>

static void elevate_for_system_data(void)
{
    jbc_cred cred;

    memset(&cred, 0, sizeof(cred));
    if (jbc_get_cred(&cred) != 0)
        return;
    cred.sonyCred |= 0x4000000000000000ULL;
    cred.sceProcType = 0x3801000000000013ULL;
    jbc_set_cred(&cred);
    setuid(0);
}

#include <orbis/Pad.h>
#include <orbis/UserService.h>
#include <orbis/libkernel.h>
#include <stdio.h>
#include <string.h>

#define ROWS 8

static uint64_t now_ms(void)
{
    return pt_mono_ns() / 1000000ull;
}

int main(void)
{
    pt_gfx g;
    pt_stats stats;
    OrbisUserServiceInitializeParams up;
    OrbisPadData pad_data;
    int user_id = 0;
    int pad = -1;
    int scroll = 0;
    int selected = 0;
    int running = 1;
    int dirty = 1;
    uint64_t delete_until = 0;
    uint32_t prev_buttons = 0;
    uint64_t toast_until = 0;
    char toast[160];
    char msg[160];

    setvbuf(stdout, NULL, _IONBF, 0);
    memset(&stats, 0, sizeof(stats));
    memset(&pad_data, 0, sizeof(pad_data));
    toast[0] = '\0';
    msg[0] = '\0';

    VLOG("main start\n");
    if (gfx_init(&g) != 0)
    {
        VLOG("gfx_init failed; parking\n");
        /* Orbis homebrew should not return from main on this toolchain: the
         * libc exit path raises SIGSYS.  Keep the process alive so the system
         * can close it cleanly from the PS button menu. */
        for (;;)
            sceKernelSleep(3600);
    }
    VLOG("gfx_init ok\n");

    memset(&up, 0, sizeof(up));
    up.priority = ORBIS_KERNEL_PRIO_FIFO_LOWEST;
    {
        int urc = sceUserServiceInitialize(&up);
        int gid = sceUserServiceGetInitialUser(&user_id);
        VLOG("user init=%x get=%x id=%x\n", urc, gid,
                              user_id);
        if (gid != 0)
            user_id = 0;
    }

    {
        int prc = scePadInit();
        pad = (prc == 0) ? scePadOpen(user_id, 0, 0, NULL) : -1;
        VLOG("pad init=%x handle=%x\n", prc, pad);
    }

    elevate_for_system_data();
    pt_repair_permissions();

    {
        int src = pt_stats_load(&stats);
        int merged = 0;
        if (src == 0 || src == 1)
            merged = pt_recover_pending(&stats, 30);
        VLOG("stats load=%x count=%u recovered=%x\n", src, stats.header.count, merged);
        pt_repair_permissions();
    }
    VLOG("plugin status=%d (0=missing 1=installed 2=enabled)\n", pt_plugin_status());

    VLOG("entering loop\n");
    while (running)
    {
        int games = ui_game_count(&stats);
        int max_scroll = games > ROWS ? games - ROWS : 0;
        int redraw = dirty;
        if (selected >= games)
            selected = games - 1;
        if (selected < 0)
            selected = 0;
        if (selected < scroll)
            scroll = selected;
        if (selected >= scroll + ROWS)
            scroll = selected - ROWS + 1;
        if (scroll > max_scroll)
            scroll = max_scroll;
        uint32_t pressed = 0;

        if (pad >= 0 && scePadReadState(pad, &pad_data) == 0)
        {
            pressed = pad_data.buttons & ~prev_buttons;
            prev_buttons = pad_data.buttons;
        }

        if (pressed & ORBIS_PAD_BUTTON_CROSS)
        {
            if (games > 0)
            {
                int ridx = ui_record_index(&stats, selected);
                if (ridx >= 0)
                {
                    const char *id = stats.records[ridx].title_id;
                    if (delete_until && now_ms() < delete_until)
                    {
                        if (pt_stats_remove(&stats, id) == 0)
                            snprintf(toast, sizeof(toast), "Deleted %s.", id);
                        else
                            snprintf(toast, sizeof(toast), "Could not delete %s.", id);
                        delete_until = 0;
                        games = ui_game_count(&stats);
                        max_scroll = games > ROWS ? games - ROWS : 0;
                        if (selected >= games)
                            selected = games - 1;
                        if (selected < 0)
                            selected = 0;
                        if (scroll > max_scroll)
                            scroll = max_scroll;
                    }
                    else
                    {
                        delete_until = now_ms() + 3000;
                        snprintf(toast, sizeof(toast), "CROSS again to delete %s.", id);
                    }
                    toast_until = now_ms() + 3500;
                    redraw = 1;
                }
            }
            else
            {
                snprintf(toast, sizeof(toast), "Close OrbisPlaytime from the PS button menu.");
                toast_until = now_ms() + 3500;
                redraw = 1;
            }
        }
        if (pressed & ORBIS_PAD_BUTTON_UP)
        {
            if (selected > 0)
                selected--;
            if (selected < scroll)
                scroll = selected;
            redraw = 1;
        }
        if (pressed & ORBIS_PAD_BUTTON_DOWN)
        {
            if (selected < games - 1)
                selected++;
            if (selected >= scroll + ROWS)
                scroll = selected - ROWS + 1;
            if (scroll > max_scroll)
                scroll = max_scroll;
            redraw = 1;
        }
        if (pressed & ORBIS_PAD_BUTTON_TRIANGLE)
        {
            ui_export_json(&stats, msg, sizeof(msg));
            snprintf(toast, sizeof(toast), "%s", msg);
            toast_until = now_ms() + 4500;
            redraw = 1;
        }
        if (pressed & ORBIS_PAD_BUTTON_SQUARE)
        {
            pt_install_plugin(msg, sizeof(msg));
            snprintf(toast, sizeof(toast), "%s", msg);
            toast_until = now_ms() + 6000;
            redraw = 1;
        }
        if (pressed & ORBIS_PAD_BUTTON_OPTIONS)
        {
            pt_stats_load(&stats);
            toast[0] = '\0';
            toast_until = 0;
            redraw = 1;
        }

        if (toast_until && now_ms() > toast_until)
        {
            toast[0] = '\0';
            toast_until = 0;
            redraw = 1;
        }

        if (scroll < 0)
            scroll = 0;
        if (scroll > max_scroll)
            scroll = max_scroll;

        if (redraw)
        {
            ui_draw(&g, &stats, scroll, selected, toast, pt_plugin_status());
            gfx_flip(&g);
            dirty = 0;
        }

        sceKernelUsleep(50000); /* UI-only idle; the plugin has no such loop */
    }

    if (pad >= 0)
        scePadClose(pad);
    gfx_shutdown(&g);
    for (;;)
        sceKernelSleep(3600);
}


