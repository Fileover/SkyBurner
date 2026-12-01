#include "platform_sdl3.h"
#include "coop.h"
#include "ppu.h"
#include "wide_playfield.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool video_wide_full_active(const Sdl3Video *vid) {
    return vid && vid->extended_mode && vid->wide_static_camera &&
           vid->aspect_mode == SB_ASPECT_21_9 &&
           vid->wide_tex && vid->wide_bg_fb && vid->wide_out_fb;
}

static void apply_logical_presentation(Sdl3Video *vid) {
    if (!vid || !vid->renderer) return;
    if (video_wide_full_active(vid)) {
        vid->logical_w = SKYBURNER_WIDE_WIDTH;
        vid->logical_h = NES_PPU_HEIGHT;
        vid->game_w = SKYBURNER_WIDE_WIDTH;
        vid->game_x = 0;
        ppu_set_wide_bg_target(vid->wide_bg_fb, wide_playfield_ppu_bg_mode);

        SDL_RendererLogicalPresentation mode = vid->integer_scale
            ? SDL_LOGICAL_PRESENTATION_INTEGER_SCALE
            : SDL_LOGICAL_PRESENTATION_LETTERBOX;
        SDL_SetRenderLogicalPresentation(vid->renderer, vid->logical_w, vid->logical_h, mode);
        return;
    }

    ppu_set_wide_bg_target(NULL, NULL);
    SkyburnerAspectMode eff_aspect = vid->extended_mode ? vid->aspect_mode : SB_ASPECT_1_1;
    int gw = vid->integer_scale ? NES_PPU_WIDTH : 320;
    int lw = NES_PPU_WIDTH;

    switch (eff_aspect) {
    case SB_ASPECT_4_3:
        lw = 320;
        gw = 320;
        break;
    case SB_ASPECT_16_9:
        lw = 426;
        break;
    case SB_ASPECT_21_9:
        lw = 560;
        break;
    case SB_ASPECT_32_9:
        lw = 852;
        break;
    case SB_ASPECT_1_1:
    default:
        lw = NES_PPU_WIDTH;
        gw = NES_PPU_WIDTH;
        break;
    }

    vid->logical_w = lw;
    vid->logical_h = NES_PPU_HEIGHT;
    vid->game_w = gw;
    vid->game_x = (lw - gw) / 2;

    SDL_RendererLogicalPresentation mode = vid->integer_scale
        ? SDL_LOGICAL_PRESENTATION_INTEGER_SCALE
        : SDL_LOGICAL_PRESENTATION_LETTERBOX;
    SDL_SetRenderLogicalPresentation(vid->renderer, vid->logical_w, vid->logical_h, mode);
}

bool sdl3_video_init(Sdl3Video *vid, Sdl3Window *win) {
    if (!vid || !win || !win->window) return false;
    memset(vid, 0, sizeof(*vid));
    vid->extended_mode = false;
    vid->integer_scale = false;
    vid->aspect_4_3 = false;
    vid->aspect_mode = SB_ASPECT_1_1;
    vid->ultrawide_wings = true;
    vid->wide_static_camera = false;
    vid->scanlines = SB_SCANLINES_OFF;

    vid->renderer = SDL_CreateRenderer(win->window, NULL);
    if (!vid->renderer) {
        fprintf(stderr, "[sdl3/video] SDL_CreateRenderer failed: %s\n", SDL_GetError());
        return false;
    }

    SDL_SetRenderVSync(vid->renderer, 1);
    apply_logical_presentation(vid);

    vid->texture = SDL_CreateTexture(vid->renderer, SDL_PIXELFORMAT_ARGB8888,
                                     SDL_TEXTUREACCESS_STREAMING,
                                     NES_PPU_WIDTH, NES_PPU_HEIGHT);
    if (!vid->texture) {
        fprintf(stderr, "[sdl3/video] SDL_CreateTexture failed: %s\n", SDL_GetError());
        sdl3_video_destroy(vid);
        return false;
    }
    SDL_SetTextureScaleMode(vid->texture, SDL_SCALEMODE_NEAREST);

    vid->wing_tex = SDL_CreateTexture(vid->renderer, SDL_PIXELFORMAT_ARGB8888,
                                      SDL_TEXTUREACCESS_STREAMING,
                                      2, NES_PPU_HEIGHT);
    if (vid->wing_tex) {
        SDL_SetTextureScaleMode(vid->wing_tex, SDL_SCALEMODE_NEAREST);
    }

    vid->wide_tex = SDL_CreateTexture(vid->renderer, SDL_PIXELFORMAT_ARGB8888,
                                      SDL_TEXTUREACCESS_STREAMING,
                                      SKYBURNER_WIDE_WIDTH, NES_PPU_HEIGHT);
    if (vid->wide_tex) {
        SDL_SetTextureScaleMode(vid->wide_tex, SDL_SCALEMODE_NEAREST);
    }

    vid->coop_fb = (uint32_t *)malloc((size_t)NES_PPU_WIDTH * NES_PPU_HEIGHT * sizeof(uint32_t));
    vid->wide_bg_fb = (uint32_t *)calloc((size_t)SKYBURNER_WIDE_WIDTH * NES_PPU_HEIGHT, sizeof(uint32_t));
    vid->wide_out_fb = (uint32_t *)calloc((size_t)SKYBURNER_WIDE_WIDTH * NES_PPU_HEIGHT, sizeof(uint32_t));
    if (!vid->coop_fb || !vid->wide_bg_fb || !vid->wide_out_fb) {
        sdl3_video_destroy(vid);
        return false;
    }
    return true;
}

void sdl3_video_set_extended_mode(Sdl3Video *vid, bool extended) {
    if (!vid) return;
    vid->extended_mode = extended;
    apply_logical_presentation(vid);
}

void sdl3_video_set_integer_scale(Sdl3Video *vid, bool integer_scale) {
    if (!vid || !vid->renderer) return;
    vid->integer_scale = integer_scale;
    apply_logical_presentation(vid);
}

void sdl3_video_set_aspect_mode(Sdl3Video *vid, SkyburnerAspectMode mode) {
    if (!vid || !vid->renderer) return;
    if ((unsigned)mode >= SB_ASPECT_COUNT) mode = SB_ASPECT_1_1;
    vid->aspect_mode = mode;
    vid->aspect_4_3 = (mode == SB_ASPECT_4_3);
    apply_logical_presentation(vid);
}

void sdl3_video_set_aspect_4_3(Sdl3Video *vid, bool aspect_4_3) {
    sdl3_video_set_aspect_mode(vid, aspect_4_3 ? SB_ASPECT_4_3 : SB_ASPECT_1_1);
}

void sdl3_video_set_ultrawide_wings(Sdl3Video *vid, bool enabled) {
    if (!vid) return;
    vid->ultrawide_wings = enabled;
}

void sdl3_video_set_wide_static_camera(Sdl3Video *vid, bool enabled) {
    if (!vid) return;
    vid->wide_static_camera = enabled;
    apply_logical_presentation(vid);
}

void sdl3_video_set_scanlines(Sdl3Video *vid, SkyburnerScanlineMode mode) {
    if (!vid) return;
    if ((unsigned)mode >= SB_SCANLINES_COUNT) mode = SB_SCANLINES_OFF;
    vid->scanlines = mode;
}

static void render_scanlines_rect(SDL_Renderer *renderer, int x, int w, SkyburnerScanlineMode scanlines) {
    if (scanlines == SB_SCANLINES_OFF || w <= 0) return;
    SDL_FRect rects[NES_PPU_HEIGHT];
    for (int y = 0; y < NES_PPU_HEIGHT; ++y) {
        rects[y].x = (float)x;
        rects[y].y = (float)y + 0.6f;
        rects[y].w = (float)w;
        rects[y].h = 0.4f;
    }
    uint8_t alpha = (scanlines == SB_SCANLINES_LIGHT) ? 52u : 104u;
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, alpha);
    SDL_RenderFillRects(renderer, rects, NES_PPU_HEIGHT);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}

static uint32_t scale_argb_half(uint32_t px) {
    uint32_t r = (((px >> 16) & 0xFFu) * 55u) / 100u;
    uint32_t g = (((px >> 8) & 0xFFu) * 55u) / 100u;
    uint32_t b = ((px & 0xFFu) * 60u) / 100u;
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

bool sdl3_video_begin_frame(Sdl3Video *vid, const uint32_t *framebuffer_256x240) {
    if (!vid || !vid->renderer || !vid->texture || !framebuffer_256x240) return false;

    if (video_wide_full_active(vid)) {
        wide_playfield_composite_560x240(vid->wide_bg_fb, framebuffer_256x240, vid->wide_out_fb);
        if (!SDL_UpdateTexture(vid->wide_tex, NULL, vid->wide_out_fb,
                               SKYBURNER_WIDE_WIDTH * (int)sizeof(uint32_t))) {
            return false;
        }
        SDL_SetRenderDrawColor(vid->renderer, 0, 0, 0, 255);
        SDL_RenderClear(vid->renderer);
        SDL_FRect full_dst = { 0.0f, 0.0f, (float)SKYBURNER_WIDE_WIDTH, (float)NES_PPU_HEIGHT };
        SDL_RenderTexture(vid->renderer, vid->wide_tex, NULL, &full_dst);
        render_scanlines_rect(vid->renderer, 0, SKYBURNER_WIDE_WIDTH, vid->scanlines);
        return true;
    }

    const uint32_t *upload_fb = framebuffer_256x240;
    if (vid->extended_mode && coop_is_enabled() && vid->coop_fb) {
        coop_composite_framebuffer(framebuffer_256x240, vid->coop_fb);
        upload_fb = vid->coop_fb;
    }

    if (!SDL_UpdateTexture(vid->texture, NULL, upload_fb, NES_PPU_WIDTH * (int)sizeof(uint32_t))) {
        return false;
    }
    SDL_SetRenderDrawColor(vid->renderer, 0, 0, 0, 255);
    SDL_RenderClear(vid->renderer);

    if (vid->extended_mode && vid->ultrawide_wings && vid->wing_tex && vid->game_x > 0) {
        uint32_t wing_cols[NES_PPU_HEIGHT * 2];
        for (int y = 0; y < NES_PPU_HEIGHT; ++y) {
            const uint32_t *row = framebuffer_256x240 + y * NES_PPU_WIDTH;
            wing_cols[y * 2]     = scale_argb_half(row[8]);
            wing_cols[y * 2 + 1] = scale_argb_half(row[NES_PPU_WIDTH - 9]);
        }
        SDL_UpdateTexture(vid->wing_tex, NULL, wing_cols, 2 * (int)sizeof(uint32_t));

        SDL_FRect src_l = { 0.0f, 0.0f, 1.0f, (float)NES_PPU_HEIGHT };
        SDL_FRect dst_l = { 0.0f, 0.0f, (float)vid->game_x, (float)NES_PPU_HEIGHT };
        SDL_RenderTexture(vid->renderer, vid->wing_tex, &src_l, &dst_l);

        SDL_FRect src_r = { 1.0f, 0.0f, 1.0f, (float)NES_PPU_HEIGHT };
        SDL_FRect dst_r = {
            (float)(vid->game_x + vid->game_w), 0.0f,
            (float)(vid->logical_w - (vid->game_x + vid->game_w)), (float)NES_PPU_HEIGHT
        };
        SDL_RenderTexture(vid->renderer, vid->wing_tex, &src_r, &dst_r);

        SDL_SetRenderDrawBlendMode(vid->renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(vid->renderer, 4, 8, 18, 95);
        SDL_RenderFillRect(vid->renderer, &dst_l);
        SDL_RenderFillRect(vid->renderer, &dst_r);
        SDL_SetRenderDrawColor(vid->renderer, 65, 130, 200, 180);
        SDL_RenderLine(vid->renderer, (float)vid->game_x - 1.0f, 0.0f,
                       (float)vid->game_x - 1.0f, (float)NES_PPU_HEIGHT);
        SDL_RenderLine(vid->renderer, (float)(vid->game_x + vid->game_w), 0.0f,
                       (float)(vid->game_x + vid->game_w), (float)NES_PPU_HEIGHT);
        SDL_SetRenderDrawBlendMode(vid->renderer, SDL_BLENDMODE_NONE);
    }

    SDL_FRect game_dst = { (float)vid->game_x, 0.0f, (float)vid->game_w, (float)NES_PPU_HEIGHT };
    SDL_RenderTexture(vid->renderer, vid->texture, NULL, &game_dst);

    if (vid->extended_mode && vid->scanlines != SB_SCANLINES_OFF) {
        render_scanlines_rect(vid->renderer, vid->game_x, vid->game_w, vid->scanlines);
    }
    return true;
}

void sdl3_video_end_frame(Sdl3Video *vid) {
    if (!vid || !vid->renderer) return;
    SDL_RenderPresent(vid->renderer);
}

bool sdl3_video_present(Sdl3Video *vid, const uint32_t *framebuffer_256x240) {
    if (!sdl3_video_begin_frame(vid, framebuffer_256x240)) return false;
    sdl3_video_end_frame(vid);
    return true;
}

void sdl3_video_destroy(Sdl3Video *vid) {
    if (!vid) return;
    ppu_set_wide_bg_target(NULL, NULL);
    free(vid->coop_fb);
    vid->coop_fb = NULL;
    free(vid->wide_bg_fb);
    vid->wide_bg_fb = NULL;
    free(vid->wide_out_fb);
    vid->wide_out_fb = NULL;
    if (vid->wide_tex) {
        SDL_DestroyTexture(vid->wide_tex);
        vid->wide_tex = NULL;
    }
    if (vid->wing_tex) {
        SDL_DestroyTexture(vid->wing_tex);
        vid->wing_tex = NULL;
    }
    if (vid->texture) {
        SDL_DestroyTexture(vid->texture);
        vid->texture = NULL;
    }
    if (vid->renderer) {
        SDL_DestroyRenderer(vid->renderer);
        vid->renderer = NULL;
    }
}
