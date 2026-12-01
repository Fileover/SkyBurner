#include "platform_sdl3.h"
#include "host_config.h"
#include "ppu.h"

#include <stdio.h>
#include <string.h>

bool sdl3_window_create(Sdl3Window *win, const char *title, int scale) {
    if (!win) return false;
    memset(win, 0, sizeof(*win));
    if (scale < 1) scale = 1;
    if (scale > 6) scale = 6;
    win->scale = scale;
    win->res_preset = SB_RES_AUTO;

    win->window = SDL_CreateWindow(title ? title : "SkyBurner (After Burner)",
                                   NES_PPU_WIDTH * scale,
                                   NES_PPU_HEIGHT * scale,
                                   SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!win->window) {
        fprintf(stderr, "[sdl3/window] SDL_CreateWindow failed: %s\n", SDL_GetError());
        return false;
    }
    SDL_SetWindowMinimumSize(win->window, NES_PPU_WIDTH, NES_PPU_HEIGHT);
    return true;
}

void sdl3_window_set_title(Sdl3Window *win, const char *title) {
    if (win && win->window && title) {
        SDL_SetWindowTitle(win->window, title);
    }
}

bool sdl3_window_apply_resolution_for_aspect(Sdl3Window *win, SkyburnerResolutionPreset preset,
                                             SkyburnerAspectMode aspect, int scale, bool extended) {
    if (!win || !win->window) return false;
    if (scale < 1) scale = 1;
    if (scale > 6) scale = 6;
    if ((unsigned)preset >= SB_RES_COUNT) preset = SB_RES_AUTO;
    win->res_preset = preset;
    win->scale = scale;
    if (win->fullscreen) return true;

    int w = 0, h = 0;
    host_config_resolution_dims_for_aspect(preset, aspect, scale, extended, &w, &h);

    SDL_DisplayID did = SDL_GetDisplayForWindow(win->window);
    SDL_Rect bounds;
    if (did != 0 && SDL_GetDisplayUsableBounds(did, &bounds) && bounds.w > 0 && bounds.h > 0) {
        if (w > bounds.w || h > bounds.h) {
            double rx = (double)bounds.w / (double)w;
            double ry = (double)bounds.h / (double)h;
            double r = rx < ry ? rx : ry;
            w = (int)((double)w * r);
            h = (int)((double)h * r);
        }
        if (w < NES_PPU_WIDTH) w = NES_PPU_WIDTH;
        if (h < NES_PPU_HEIGHT) h = NES_PPU_HEIGHT;
    }

    if (!SDL_SetWindowSize(win->window, w, h)) {
        return false;
    }
    SDL_SetWindowPosition(win->window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    return true;
}

bool sdl3_window_apply_resolution(Sdl3Window *win, SkyburnerResolutionPreset preset, int scale) {
    return sdl3_window_apply_resolution_for_aspect(win, preset, SB_ASPECT_1_1, scale, false);
}

void sdl3_window_toggle_fullscreen(Sdl3Window *win) {
    if (!win || !win->window) return;
    bool next = !win->fullscreen;
    if (SDL_SetWindowFullscreen(win->window, next)) {
        win->fullscreen = next;
    }
}

void sdl3_window_destroy(Sdl3Window *win) {
    if (!win) return;
    if (win->window) {
        SDL_DestroyWindow(win->window);
        win->window = NULL;
    }
    win->fullscreen = false;
}
