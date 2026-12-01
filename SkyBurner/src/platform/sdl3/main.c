#include "platform_sdl3.h"
#include "cheats.h"
#include "coop.h"
#include "cpu6502.h"
#include "cyc_hooks_rt.h"
#include "cyc_recomp.h"
#include "cyc_trace.h"
#include "game.h"
#include "host_config.h"
#include "input_config.h"
#include "machine.h"
#include "menu_state.h"
#include "netplay.h"
#include "overlay.h"
#include "replay.h"
#include "rewind.h"
#include "savestate.h"
#include "wide_playfield.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *resolve_default_rom(void) {
    static const char *CANDIDATES[] = {
        "rom/After Burner (Japan) (En).nes",
        "../rom/After Burner (Japan) (En).nes",
        "../../rom/After Burner (Japan) (En).nes",
        "../../../rom/After Burner (Japan) (En).nes",
    };
    for (size_t i = 0; i < sizeof(CANDIDATES) / sizeof(CANDIDATES[0]); ++i) {
        FILE *fp = fopen(CANDIDATES[i], "rb");
        if (fp) {
            fclose(fp);
            return CANDIDATES[i];
        }
    }
    return NULL;
}

static bool file_exists(const char *path) {
    if (!path || !path[0]) return false;
    FILE *fp = fopen(path, "rb");
    if (!fp) return false;
    fclose(fp);
    return true;
}

static void print_usage(const char *argv0) {
    fprintf(stderr,
            "Usage: %s [--rom <path.nes>] [--headless] [--sdl-check] [--frames N]\n"
            "          [--input <script.txt>] [--scale <1..6>] [--pure | --enhanced | --extended]\n"
            "          [--coop-2jets] [--coop-lives <shared|independent>]\n"
            "          [--aspect <1:1|4:3|16:9|21:9|32:9>] [--aspect-4-3]\n"
            "          [--resolution <auto|1080p|1440p|4k|21:9-1080p|21:9-1440p|32:9-1080p|32:9-1440p>]\n"
            "          [--no-wide-wings] [--wide-static-camera | --no-wide-static-camera]\n"
            "          [--integer-scale] [--scanlines <off|light|medium>]\n"
            "          [--hud-overlay] [--settings-config <file.cfg>] [--no-settings]\n"
            "          [--enable-hooks] [--socd-filter] [--allow-unverified-rom] [--no-trace] [--mute]\n"
            "          [--startup-smoke] [--menu-smoke] [--netplay-selftest] [--miss-log <seeds.txt>]\n"
            "          [--save-state <file.sbs>] [--load-state <file.sbs>]\n"
            "          [--record-replay <file.sbr>] [--play-replay <file.sbr>]\n"
            "          [--dump-frames <file.jsonl>] [--dump-final-dir <dir>] [--observe-line <N>]\n"
            "          [--controls-config <file.cfg>] [--input-preset <default|arcade_triggers>]\n"
            "          [--print-controls] [--rewind-capacity <N>] [--rewind-stride <K>]\n"
            "          [--no-rewind] [--cheat-lives] [--cheat-missiles] [--cheat-invuln]\n"
            "          [--start-stage <1..24>] [--cheat-ram <ADDR:VAL[:CMP]>]\n"
            "          [--cheats-file <file.cfg>]\n",
            argv0);
}

typedef struct {
    FILE *jsonl_fp;
    uint32_t frame_num;
    uint8_t final_ram[2048];
    uint8_t final_oam[256];
    uint8_t final_ciram[2048];
    uint8_t final_pal[32];
    uint32_t *final_fb;
    bool has_final_snapshot;
} FrameDumpCtx;

static uint32_t compute_pal_crc32(uint8_t out_masked[32]) {
    uint8_t tmp[32];
    for (int i = 0; i < 32; ++i) {
        int src = ((i & 0x13) == 0x10) ? (i & ~0x10) : i;
        tmp[i] = (uint8_t)(g_sb.ppu.palette[src] & 0x3Fu);
        if (out_masked) out_masked[i] = tmp[i];
    }
    return skyburner_crc32(tmp, sizeof(tmp));
}

static void capture_frame_dump_cb(void *vctx) {
    FrameDumpCtx *ctx = (FrameDumpCtx *)vctx;
    if (!ctx) return;

    uint8_t masked_pal[32];
    uint32_t ram_crc = skyburner_crc32(g_sb.ram, sizeof(g_sb.ram));
    uint32_t oam_crc = skyburner_crc32(g_sb.ppu.oam, sizeof(g_sb.ppu.oam));
    uint32_t ciram_crc = skyburner_crc32(g_sb.ppu.ciram, sizeof(g_sb.ppu.ciram));
    uint32_t pal_crc = compute_pal_crc32(masked_pal);
    uint32_t fb_crc = machine_framebuffer_crc32();

    memcpy(ctx->final_ram, g_sb.ram, sizeof(ctx->final_ram));
    memcpy(ctx->final_oam, g_sb.ppu.oam, sizeof(ctx->final_oam));
    memcpy(ctx->final_ciram, g_sb.ppu.ciram, sizeof(ctx->final_ciram));
    memcpy(ctx->final_pal, masked_pal, sizeof(ctx->final_pal));
    if (ctx->final_fb) {
        memcpy(ctx->final_fb, g_sb.ppu.framebuffer,
               (size_t)NES_PPU_WIDTH * NES_PPU_HEIGHT * sizeof(uint32_t));
    }
    ctx->has_final_snapshot = true;

    if (ctx->jsonl_fp) {
        const NesApu *a = &g_sb.apu;
        unsigned p1_vol = a->pulse[0].env.volume_period;
        unsigned p2_vol = a->pulse[1].env.volume_period;
        unsigned n_vol  = a->noise.env.volume_period;
        unsigned n_per  = a->noise.timer_reload > 0u ? (unsigned)(a->noise.timer_reload - 1u) : 0u;
        unsigned d_per  = a->dmc.timer_reload > 0u ? (unsigned)(a->dmc.timer_reload - 1u) : 0u;

        fprintf(ctx->jsonl_fp,
                "{\"frame\":%u,\"cycles\":%llu,\"pc\":%u,\"zp_f9\":%u,"
                "\"ram_crc32\":\"%08X\",\"oam_crc32\":\"%08X\","
                "\"ciram_crc32\":\"%08X\",\"pal_crc32\":\"%08X\","
                "\"fb_crc32\":\"%08X\",\"sprite0_hits\":%llu,"
                "\"zp_e0_e7\":\"%02X%02X%02X%02X%02X%02X%02X%02X\","
                "\"zp_fc_ff\":\"%02X%02X%02X%02X\","
                "\"zp_f5_f8\":\"%02X%02X%02X%02X\","
                "\"apu\":{\"sq1\":[%u,%u,%u,%u,%u,%u],"
                "\"sq2\":[%u,%u,%u,%u,%u,%u],"
                "\"tri\":[%u,%u,%u,%u,%u],"
                "\"noi\":[%u,%u,%u,%u,%u,%u],"
                "\"dmc\":[%u,%u,%u,%u,%u,%u,%u],"
                "\"fc\":[%u,%u,%u]}}\n",
                ctx->frame_num,
                (unsigned long long)g_sb.stats.total_cycles,
                (unsigned)cpu.pc,
                (unsigned)g_sb.ram[0xF9],
                ram_crc, oam_crc, ciram_crc, pal_crc, fb_crc,
                (unsigned long long)g_sb.ppu.sprite0_hits,
                g_sb.ram[0xE0], g_sb.ram[0xE1], g_sb.ram[0xE2], g_sb.ram[0xE3],
                g_sb.ram[0xE4], g_sb.ram[0xE5], g_sb.ram[0xE6], g_sb.ram[0xE7],
                g_sb.ram[0xFC], g_sb.ram[0xFD], g_sb.ram[0xFE], g_sb.ram[0xFF],
                g_sb.ram[0xF5], g_sb.ram[0xF6], g_sb.ram[0xF7], g_sb.ram[0xF8],
                a->pulse[0].enabled ? 1u : 0u, (unsigned)a->pulse[0].duty,
                (unsigned)a->pulse[0].timer_reload, p1_vol,
                a->pulse[0].env.constant_vol ? 1u : 0u, (unsigned)a->pulse[0].length_counter,
                a->pulse[1].enabled ? 1u : 0u, (unsigned)a->pulse[1].duty,
                (unsigned)a->pulse[1].timer_reload, p2_vol,
                a->pulse[1].env.constant_vol ? 1u : 0u, (unsigned)a->pulse[1].length_counter,
                a->triangle.enabled ? 1u : 0u, (unsigned)a->triangle.timer_reload,
                (unsigned)a->triangle.linear_reload_val,
                a->triangle.control ? 1u : 0u, (unsigned)a->triangle.length_counter,
                a->noise.enabled ? 1u : 0u, n_per, a->noise.mode ? 1u : 0u, n_vol,
                a->noise.env.constant_vol ? 1u : 0u, (unsigned)a->noise.length_counter,
                (unsigned)a->dmc.sample_addr, (unsigned)a->dmc.sample_len,
                a->dmc.loop ? 1u : 0u, a->dmc.irq_enabled ? 1u : 0u,
                d_per, (unsigned)a->dmc.bytes_rem, (unsigned)a->dmc.output_level,
                (unsigned)a->frame_mode_5step,
                a->frame_irq_inhibit ? 1u : 0u,
                a->frame_irq_flag ? 1u : 0u);
    }
}

static bool write_bin_file(const char *dir, const char *name, const void *data, size_t len) {
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *fp = fopen(path, "wb");
    if (!fp) return false;
    bool ok = (fwrite(data, 1, len, fp) == len);
    fclose(fp);
    return ok;
}

static void print_report(bool ok, bool extended_mode, bool hooks_on, bool socd_on, bool trace_on,
                         SkyburnerAspectMode aspect, SkyburnerResolutionPreset res_preset) {
    CycHookStats total_hook_stats;
    cyc_hooks_stats(-1, &total_hook_stats);
    SkyburnerGameTelemetry telem = skyburner_game_telemetry();
    SkyburnerGameplayHud hud = cheats_read_hud_telemetry();
    const SkyburnerCoopState *cst = coop_get_state();
    char cheat_buf[160];
    cheats_format_summary(cheat_buf, sizeof(cheat_buf));

    printf("SkyBurner Harness Report\n");
    printf("  Program            : %s (%s)\n", cyc_native_program_name, cyc_native_display_name);
    printf("  Compiled PRG FNV1a : 0x%08X (cart 0x%08X)\n", cyc_native_prg_hash, cyc_native_cart_hash);
    printf("  ROM SHA-256        : %s (%s)\n", g_sb.rom.file_sha256,
           g_sb.rom.verified_japan_rev ? "VERIFIED_JAPAN" : "UNVERIFIED");
    printf("  ROM Mapper / Sizes : %u (sub %u), PRG=%zu, CHR=%zu\n",
           g_sb.rom.mapper, g_sb.rom.submapper, g_sb.rom.prg_size, g_sb.rom.chr_size);
    printf("  Run Mode           : %s (coop_2jets=%s wide_static=%s aspect=%s res=%s)\n",
           extended_mode ? "ENHANCED" : "PURE",
           coop_is_enabled() ? "ON" : "OFF",
           wide_playfield_is_enabled() ? "ON" : "OFF",
           host_config_aspect_key(extended_mode ? aspect : SB_ASPECT_1_1),
           host_config_resolution_key(res_preset));
    printf("  Options            : hooks=%s socd_filter=%s trace=%s\n",
           hooks_on ? "ON" : "OFF", socd_on ? "ON" : "OFF", trace_on ? "ON" : "OFF");
    printf("  Cheats / Mods      : %s (hash=0x%08X)\n", cheat_buf, cheats_config_hash());
    if (coop_is_enabled()) {
        printf("  2-Jet Co-op [EXT]  : state=%u p2=(%u,%u) pose=%u lives=%u missiles=%u kills=%u p2_score=%u\n",
               (unsigned)cst->state, (unsigned)cst->x, (unsigned)cst->y, (unsigned)cst->pose,
               (unsigned)cst->lives, (unsigned)cst->missiles, cst->kills, cst->score);
    }
    printf("  Status             : %s (jammed=%u timed_out=%u)\n",
           ok ? "OK" : "FAILED", cpu.jammed, g_sb.stats.timed_out ? 1u : 0u);
    printf("  Frames / Cycles    : %u frames, %llu cycles\n",
           g_sb.stats.frames_executed, (unsigned long long)g_sb.stats.total_cycles);
    printf("  Dispatch           : native=%llu interp=%llu oam_dma=%llu\n",
           (unsigned long long)g_sb.stats.native_dispatches,
           (unsigned long long)g_sb.stats.interp_steps,
           (unsigned long long)g_sb.stats.oam_dma_count);
    printf("  Guest Telemetry    : PC=$%04X ZP[$F9]_NMI=%u NMI_lines=%llu Sprite0_hits=%llu\n",
           cpu.pc, g_sb.ram[0xF9],
           (unsigned long long)g_sb.ppu.nmi_count,
           (unsigned long long)g_sb.ppu.sprite0_hits);
    printf("  After Burner HUD   : active=%s demo=%s stage=%u lives=%u missiles=%u score=%u\n",
           hud.in_gameplay ? "YES" : "NO",
           hud.in_demo ? "YES" : "NO",
           (unsigned)hud.stage_num,
           (unsigned)hud.lives,
           (unsigned)hud.missiles,
           hud.score);
    printf("  Sunsoft-4 Mapper   : prg_writes=%llu (mask=0x%02X) chr_writes=%llu nt_rom=%llu nt_ctrl=%llu\n",
           (unsigned long long)g_sb.mapper.prg_writes, g_sb.mapper.prg_banks_seen_mask,
           (unsigned long long)g_sb.mapper.chr_writes,
           (unsigned long long)g_sb.mapper.nt_rom_writes,
           (unsigned long long)g_sb.mapper.nt_ctrl_writes);
    printf("  Video / Audio      : fb_crc32=0x%08X apu_samples=%llu apu_nonzero=%llu\n",
           machine_framebuffer_crc32(),
           (unsigned long long)g_sb.apu.total_samples,
           (unsigned long long)g_sb.apu.nonzero_samples);
    printf("  Hooks              : fired=%llu handled=%llu mismatched=%llu (nmi=%llu ctrl=%llu)\n",
           (unsigned long long)total_hook_stats.fired,
           (unsigned long long)total_hook_stats.handled,
           (unsigned long long)total_hook_stats.mismatched,
           (unsigned long long)telem.nmi_hits,
           (unsigned long long)telem.ctrl_hits);
    printf("  cyc_trace_hash     : 0x%016llX\n", (unsigned long long)cyc_trace_hash);
    printf("  cyc_mem_hash       : 0x%016llX\n", (unsigned long long)machine_current_mem_hash());
    printf("  state_digest       : 0x%016llX\n", (unsigned long long)machine_state_digest());
}

static void update_window_title(Sdl3Window *win, const SkyburnerMenuState *menu, const SkyburnerRewind *rw,
                                const Sdl3Video *vid, bool extended_mode,
                                bool paused, bool muted, bool hooks_on, bool cheats_on,
                                bool recording, bool playing_replay, bool rewinding,
                                const char *status_msg) {
    char title[512];
    if (menu && menu->startup_prompt) {
        snprintf(title, sizeof(title),
                 "SkyBurner - Select Mode (Pure / Enhanced)");
        sdl3_window_set_title(win, title);
        return;
    }
    if (menu && menu->locked_pure) {
        snprintf(title, sizeof(title),
                 "SkyBurner - After Burner [PURE]%s",
                 muted ? " [MUTE]" : "");
        sdl3_window_set_title(win, title);
        return;
    }
    if (menu && menu->open && menu->capturing_bind) {
        snprintf(title, sizeof(title),
                 "SkyBurner - REMAP %s: Press key or PlayStation button (Esc=Cancel)",
                 input_config_action_label(menu->capture_action));
        sdl3_window_set_title(win, title);
        return;
    }

    char hud_str[64] = "";
    SkyburnerGameplayHud hud = cheats_read_hud_telemetry();
    if (hud.in_gameplay) {
        snprintf(hud_str, sizeof(hud_str), " [STG:%02u L:%u M:%02u SCR:%u]",
                 (unsigned)hud.stage_num, (unsigned)hud.lives,
                 (unsigned)hud.missiles, hud.score);
    }

    char slot_str[16] = "";
    if (menu && menu->selected_slot != 0) {
        snprintf(slot_str, sizeof(slot_str), " [S%d]", menu->selected_slot);
    }

    char rew_str[32] = "";
    if (rewinding) {
        snprintf(rew_str, sizeof(rew_str), " [REWIND %.1fs]", rewind_buffered_seconds(rw));
    }

    char disp_str[32] = "";
    if (extended_mode && vid) {
        snprintf(disp_str, sizeof(disp_str), " [%s/%s]",
                 menu_state_aspect_label(vid->aspect_mode),
                 menu_state_resolution_label(win ? win->res_preset : SB_RES_AUTO));
    }

    snprintf(title, sizeof(title),
             "SkyBurner - After Burner [%s]%s%s%s%s%s%s%s%s%s%s%s%s%s%s%s",
             extended_mode ? "ENH" : "PURE",
             (extended_mode && wide_playfield_is_enabled()) ? " [21:9-STATIC]" : "",
             coop_is_enabled() ? " [2-JET]" : "",
             disp_str,
             (menu && menu->open) ? " [MENU]" : "",
             paused ? " [PAUSED]" : "",
             muted ? " [MUTE]" : "",
             hooks_on ? " [HOOKS]" : "",
             cheats_on ? " [CHEATS]" : "",
             recording ? " [REC]" : "",
             playing_replay ? " [REPLAY]" : "",
             slot_str,
             rew_str,
             hud_str,
             (status_msg && status_msg[0]) ? " - " : "",
             (status_msg && status_msg[0]) ? status_msg : "");
    sdl3_window_set_title(win, title);
}

static bool run_menu_smoke_step(Sdl3Overlay *ov, Sdl3Video *vid, SkyburnerMenuState *menu,
                                bool *hud_banner, uint32_t frame_idx) {
    static const char *SMOKE_SLOT = "_skyburner_smoke_slot0.sbs";
    char err[256];

    if (frame_idx == 2u) {
        if (!savestate_save_file(SMOKE_SLOT, err, sizeof(err))) {
            fprintf(stderr, "[menu-smoke] savestate_save_file failed: %s\n", err);
            remove(SMOKE_SLOT);
            return false;
        }
        menu_state_open(menu, true);
        menu->tab = SB_MENU_TAB_GAME;
        menu->selected_slot = 0;
        sdl3_overlay_refresh_slot(ov, vid->renderer, 0, SMOKE_SLOT);
        remove(SMOKE_SLOT);
        if (!ov->slot_info[0].valid_format || !ov->slot_info[0].compatible || !ov->slot_has_thumb[0]) {
            fprintf(stderr, "[menu-smoke] thumbnail inspection/upload failed (valid=%d compat=%d thumb=%d)\n",
                    ov->slot_info[0].valid_format ? 1 : 0,
                    ov->slot_info[0].compatible ? 1 : 0,
                    ov->slot_has_thumb[0] ? 1 : 0);
            return false;
        }
        menu_state_set_status(menu, "Smoke Slot 0 Thumb OK");
    } else if (frame_idx == 4u) {
        menu->tab = SB_MENU_TAB_MODS;
    } else if (frame_idx == 6u) {
        menu->tab = SB_MENU_TAB_CONTROLS;
    } else if (frame_idx == 8u) {
        menu->tab = SB_MENU_TAB_DISPLAY;
    } else if (frame_idx == 10u) {
        menu_state_open(menu, false);
        *hud_banner = true;
    }
    return true;
}

static void populate_overlay_snapshot(Sdl3OverlaySnapshot *snap, const Sdl3Window *win,
                                      const Sdl3Video *vid, const Sdl3Audio *aud, bool audio_ok,
                                      const Sdl3Input *inp, const SkyburnerRewind *rw,
                                      bool extended_mode, bool paused, bool hud_banner,
                                      bool settings_persistent, bool recording_live,
                                      bool has_loaded_replay) {
    memset(snap, 0, sizeof(*snap));
    snap->paused = paused;
    snap->muted = audio_ok ? aud->muted : true;
    snap->fullscreen = win->fullscreen;
    snap->extended_mode = extended_mode;
    snap->coop_2jets = coop_is_enabled();
    snap->coop_lives_policy = coop_get_lives_policy();
    snap->coop_state = *coop_get_state();
    snap->integer_scale = vid->integer_scale;
    snap->aspect_4_3 = vid->aspect_4_3;
    snap->aspect_mode = vid->aspect_mode;
    snap->resolution_preset = win->res_preset;
    snap->ultrawide_wings = vid->ultrawide_wings;
    snap->wide_static_camera = vid->wide_static_camera;
    snap->scanlines = vid->scanlines;
    snap->hud_banner = hud_banner;
    snap->settings_persistent = settings_persistent;
    snap->hooks_enabled = skyburner_game_hooks_enabled();
    snap->recording_replay = recording_live;
    snap->playing_replay = has_loaded_replay;
    snap->rewind_enabled = rw->enabled;
    snap->rewind_seconds = rewind_buffered_seconds(rw);
    snap->rewind_slots = rewind_count(rw);
    snap->connected_gamepads = sdl3_input_connected_gamepad_count(inp);
    snap->input_cfg = &inp->config;
    snap->cheat_cfg = cheats_get_config();
    snap->hud = cheats_read_hud_telemetry();
    snap->cheats_hash = cheats_config_hash();
    snap->frames_executed = g_sb.stats.frames_executed;
}

static void persist_host_settings(bool enabled, const char *path, SkyburnerHostConfig *cfg,
                                  bool extended_mode, const Sdl3Window *win, const Sdl3Video *vid,
                                  const Sdl3Audio *aud, bool audio_ok, bool hud_banner) {
    if (!enabled || !cfg || !path || !path[0]) return;
    cfg->version = SKYBURNER_HOST_CONFIG_VERSION;
    cfg->extended_mode = extended_mode;
    cfg->coop_2jets = coop_is_enabled();
    cfg->coop_lives_policy = (int)coop_get_lives_policy();
    cfg->window_scale = win->scale;
    cfg->resolution_preset = win->res_preset;
    cfg->fullscreen = win->fullscreen;
    cfg->integer_scale = vid->integer_scale;
    cfg->aspect_mode = vid->aspect_mode;
    cfg->aspect_4_3 = (vid->aspect_mode == SB_ASPECT_4_3);
    cfg->ultrawide_wings = vid->ultrawide_wings;
    cfg->wide_static_camera = vid->wide_static_camera;
    cfg->scanlines = vid->scanlines;
    cfg->hud_banner = hud_banner;
    cfg->audio_muted = audio_ok ? aud->muted : cfg->audio_muted;
    char err[256];
    if (!host_config_save_file(cfg, path, err, sizeof(err))) {
        fprintf(stderr, "[host_config] %s\n", err);
    }
}

static bool should_enable_wide_playfield(bool extended_mode, SkyburnerAspectMode aspect, bool wide_static_cam) {
    return extended_mode && wide_static_cam && (aspect == SB_ASPECT_21_9);
}

static void enter_locked_pure_mode(bool *io_extended_mode, bool *io_hooks_enabled,
                                   bool *io_socd_filter, bool *io_paused, bool *io_hud_banner,
                                   SkyburnerMenuState *menu, SkyburnerRewind *rw,
                                   Sdl3Window *win, Sdl3Video *vid) {
    if (io_extended_mode) *io_extended_mode = false;
    wide_playfield_set_enabled(false);
    ppu_set_wide_bg_target(NULL, NULL);
    coop_set_enabled(false);
    cheats_init();
    if (io_hooks_enabled) *io_hooks_enabled = false;
    skyburner_game_set_hooks_enabled(false);
    if (io_socd_filter) *io_socd_filter = false;
    g_sb.input.socd_neutral = false;
    if (rw) rewind_shutdown(rw);
    if (io_paused) *io_paused = false;
    if (io_hud_banner) *io_hud_banner = false;
    if (win) sdl3_window_apply_resolution_for_aspect(win, SB_RES_AUTO, SB_ASPECT_1_1, win->scale, false);
    if (vid) {
        sdl3_video_set_integer_scale(vid, false);
        sdl3_video_set_aspect_mode(vid, SB_ASPECT_1_1);
        sdl3_video_set_scanlines(vid, SB_SCANLINES_OFF);
        sdl3_video_set_ultrawide_wings(vid, false);
        sdl3_video_set_wide_static_camera(vid, false);
        sdl3_video_set_extended_mode(vid, false);
    }
    if (menu) menu_state_lock_pure(menu, true);
}

static void apply_enhanced_mode_settings(bool *io_extended_mode, bool *io_socd_filter,
                                         const SkyburnerInputConfig *inp_cfg,
                                         const SkyburnerHostConfig *host_cfg,
                                         bool sdl_check, size_t rewind_capacity,
                                         uint32_t rewind_stride, SkyburnerRewind *rw,
                                         SkyburnerMenuState *menu, Sdl3Window *win,
                                         Sdl3Video *vid, Sdl3Audio *aud, bool audio_ok,
                                         bool *io_hud_banner) {
    if (menu) menu_state_lock_pure(menu, false);
    if (io_extended_mode) *io_extended_mode = true;
    if (io_socd_filter && inp_cfg) {
        *io_socd_filter = inp_cfg->socd_neutral;
        g_sb.input.socd_neutral = *io_socd_filter;
    }
    if (rw && !sdl_check && rewind_capacity > 0u && !rw->enabled) {
        rewind_init(rw, rewind_capacity, rewind_stride);
    }
    if (host_cfg) {
        coop_set_lives_policy((SkyburnerCoopLivesPolicy)host_cfg->coop_lives_policy);
        if (host_cfg->coop_2jets) coop_set_enabled(true);
        wide_playfield_set_enabled(should_enable_wide_playfield(
            true, host_cfg->aspect_mode, host_cfg->wide_static_camera));
        if (win) {
            if (host_cfg->fullscreen && !win->fullscreen && !sdl_check) {
                sdl3_window_toggle_fullscreen(win);
            }
            sdl3_window_apply_resolution_for_aspect(win, host_cfg->resolution_preset,
                                                    host_cfg->aspect_mode, host_cfg->window_scale, true);
        }
        if (vid) {
            sdl3_video_set_integer_scale(vid, host_cfg->integer_scale);
            sdl3_video_set_aspect_mode(vid, host_cfg->aspect_mode);
            sdl3_video_set_scanlines(vid, host_cfg->scanlines);
            sdl3_video_set_ultrawide_wings(vid, host_cfg->ultrawide_wings);
            sdl3_video_set_wide_static_camera(vid, host_cfg->wide_static_camera);
            sdl3_video_set_extended_mode(vid, true);
        }
        if (audio_ok && aud) sdl3_audio_set_muted(aud, host_cfg->audio_muted);
        if (io_hud_banner) *io_hud_banner = host_cfg->hud_banner;
    } else if (vid) {
        wide_playfield_set_enabled(should_enable_wide_playfield(true, vid->aspect_mode, vid->wide_static_camera));
        sdl3_video_set_extended_mode(vid, true);
    }
}

/* startup smoke state transitions are handled inline per frame in main loop */

int main(int argc, char **argv) {
    const char *rom_path = NULL;
    const char *input_path = NULL;
    const char *miss_log_path = NULL;
    const char *save_state_path = NULL;
    const char *load_state_path = NULL;
    const char *record_replay_path = NULL;
    const char *play_replay_path = NULL;
    const char *dump_frames_path = NULL;
    const char *dump_final_dir = NULL;
    const char *controls_config_path = "skyburner_controls.cfg";
    bool controls_config_explicit = false;
    const char *settings_config_path = "skyburner_settings.cfg";
    bool settings_config_explicit = false;
    bool no_settings = false;
    const char *input_preset = NULL;
    bool print_controls = false;
    const char *cheats_file_path = NULL;
    const char *pending_ram_codes[SKYBURNER_MAX_RAM_CHEATS];
    size_t pending_ram_count = 0;
    bool req_cheat_lives = false;
    bool req_cheat_missiles = false;
    bool req_cheat_invuln = false;
    int req_start_stage = 0;

    size_t rewind_capacity = 300u;
    uint32_t rewind_stride = 2u;
    int observe_line = -1;
    uint32_t frames = 0;
    bool frames_set = false;
    int scale = 3;
    bool scale_cli_set = false;
    bool headless = false;
    bool sdl_check = false;
    bool netplay_selftest = false;
    bool enable_hooks = false;
    bool socd_filter = false;
    bool socd_cli_set = false;
    bool allow_unverified = false;
    bool trace_enabled = true;
    bool start_muted = false;
    bool mute_cli_set = false;
    bool pure_cli_set = false;
    bool extended_cli_set = false;
    bool start_coop_2jets = false;
    bool coop_cli_set = false;
    int start_coop_lives = 0;
    bool coop_lives_cli_set = false;
    bool start_integer_scale = false;
    bool integer_scale_cli_set = false;
    SkyburnerAspectMode start_aspect_mode = SB_ASPECT_21_9;
    bool aspect_cli_set = false;
    SkyburnerResolutionPreset start_resolution = SB_RES_AUTO;
    bool resolution_cli_set = false;
    bool start_wide_wings = false;
    bool wide_wings_cli_set = false;
    bool start_wide_static_cam = true;
    bool wide_static_cli_set = false;
    SkyburnerScanlineMode start_scanlines = SB_SCANLINES_OFF;
    bool scanlines_cli_set = false;
    bool start_hud_banner = false;
    bool hud_cli_set = false;
    bool menu_smoke = false;
    bool startup_smoke = false;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--rom") == 0 && i + 1 < argc) {
            rom_path = argv[++i];
        } else if (strcmp(argv[i], "--input") == 0 && i + 1 < argc) {
            input_path = argv[++i];
        } else if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            frames = (uint32_t)strtoul(argv[++i], NULL, 10);
            frames_set = true;
        } else if (strcmp(argv[i], "--scale") == 0 && i + 1 < argc) {
            scale = atoi(argv[++i]);
            scale_cli_set = true;
        } else if (strcmp(argv[i], "--pure") == 0) {
            pure_cli_set = true;
        } else if (strcmp(argv[i], "--extended") == 0 || strcmp(argv[i], "--enhanced") == 0) {
            extended_cli_set = true;
        } else if (strcmp(argv[i], "--coop-2jets") == 0) {
            start_coop_2jets = true;
            coop_cli_set = true;
        } else if (strcmp(argv[i], "--coop-lives") == 0 && i + 1 < argc) {
            const char *cl = argv[++i];
            if (!host_config_parse_coop_lives(cl, &start_coop_lives)) {
                fprintf(stderr, "ERROR: --coop-lives must be shared or independent.\n");
                return 2;
            }
            coop_lives_cli_set = true;
        } else if (strcmp(argv[i], "--headless") == 0) {
            headless = true;
        } else if (strcmp(argv[i], "--sdl-check") == 0) {
            sdl_check = true;
        } else if (strcmp(argv[i], "--menu-smoke") == 0) {
            menu_smoke = true;
        } else if (strcmp(argv[i], "--startup-smoke") == 0) {
            startup_smoke = true;
        } else if (strcmp(argv[i], "--netplay-selftest") == 0) {
            netplay_selftest = true;
        } else if (strcmp(argv[i], "--enable-hooks") == 0) {
            enable_hooks = true;
        } else if (strcmp(argv[i], "--socd-filter") == 0) {
            socd_filter = true;
            socd_cli_set = true;
        } else if (strcmp(argv[i], "--allow-unverified-rom") == 0) {
            allow_unverified = true;
        } else if (strcmp(argv[i], "--no-trace") == 0) {
            trace_enabled = false;
        } else if (strcmp(argv[i], "--mute") == 0) {
            start_muted = true;
            mute_cli_set = true;
        } else if (strcmp(argv[i], "--integer-scale") == 0) {
            start_integer_scale = true;
            integer_scale_cli_set = true;
        } else if (strcmp(argv[i], "--aspect-4-3") == 0) {
            start_aspect_mode = SB_ASPECT_4_3;
            aspect_cli_set = true;
        } else if (strcmp(argv[i], "--aspect") == 0 && i + 1 < argc) {
            const char *am = argv[++i];
            if (!host_config_parse_aspect(am, &start_aspect_mode)) {
                fprintf(stderr, "ERROR: --aspect must be 1:1, 4:3, 16:9, 21:9, or 32:9.\n");
                return 2;
            }
            aspect_cli_set = true;
        } else if (strcmp(argv[i], "--resolution") == 0 && i + 1 < argc) {
            const char *rp = argv[++i];
            if (!host_config_parse_resolution(rp, &start_resolution)) {
                fprintf(stderr, "ERROR: --resolution must be auto, 1080p, 1440p, 4k, 21:9-1080p, 21:9-1440p, 32:9-1080p, or 32:9-1440p.\n");
                return 2;
            }
            resolution_cli_set = true;
        } else if (strcmp(argv[i], "--no-wide-wings") == 0) {
            start_wide_wings = false;
            wide_wings_cli_set = true;
        } else if (strcmp(argv[i], "--wide-static-camera") == 0) {
            start_wide_static_cam = true;
            wide_static_cli_set = true;
        } else if (strcmp(argv[i], "--no-wide-static-camera") == 0) {
            start_wide_static_cam = false;
            wide_static_cli_set = true;
        } else if (strcmp(argv[i], "--scanlines") == 0 && i + 1 < argc) {
            const char *sm = argv[++i];
            if (!host_config_parse_scanlines(sm, &start_scanlines)) {
                fprintf(stderr, "ERROR: --scanlines must be off, light, or medium.\n");
                return 2;
            }
            scanlines_cli_set = true;
        } else if (strcmp(argv[i], "--hud-overlay") == 0) {
            start_hud_banner = true;
            hud_cli_set = true;
        } else if (strcmp(argv[i], "--settings-config") == 0 && i + 1 < argc) {
            settings_config_path = argv[++i];
            settings_config_explicit = true;
        } else if (strcmp(argv[i], "--no-settings") == 0) {
            no_settings = true;
        } else if (strcmp(argv[i], "--miss-log") == 0 && i + 1 < argc) {
            miss_log_path = argv[++i];
        } else if (strcmp(argv[i], "--save-state") == 0 && i + 1 < argc) {
            save_state_path = argv[++i];
        } else if (strcmp(argv[i], "--load-state") == 0 && i + 1 < argc) {
            load_state_path = argv[++i];
        } else if (strcmp(argv[i], "--record-replay") == 0 && i + 1 < argc) {
            record_replay_path = argv[++i];
        } else if (strcmp(argv[i], "--play-replay") == 0 && i + 1 < argc) {
            play_replay_path = argv[++i];
        } else if (strcmp(argv[i], "--dump-frames") == 0 && i + 1 < argc) {
            dump_frames_path = argv[++i];
        } else if (strcmp(argv[i], "--dump-final-dir") == 0 && i + 1 < argc) {
            dump_final_dir = argv[++i];
        } else if (strcmp(argv[i], "--observe-line") == 0 && i + 1 < argc) {
            observe_line = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--controls-config") == 0 && i + 1 < argc) {
            controls_config_path = argv[++i];
            controls_config_explicit = true;
        } else if (strcmp(argv[i], "--input-preset") == 0 && i + 1 < argc) {
            input_preset = argv[++i];
        } else if (strcmp(argv[i], "--print-controls") == 0) {
            print_controls = true;
        } else if (strcmp(argv[i], "--rewind-capacity") == 0 && i + 1 < argc) {
            rewind_capacity = (size_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--rewind-stride") == 0 && i + 1 < argc) {
            rewind_stride = (uint32_t)strtoul(argv[++i], NULL, 10);
            if (rewind_stride == 0u) rewind_stride = 1u;
        } else if (strcmp(argv[i], "--no-rewind") == 0) {
            rewind_capacity = 0u;
        } else if (strcmp(argv[i], "--cheat-lives") == 0) {
            req_cheat_lives = true;
        } else if (strcmp(argv[i], "--cheat-missiles") == 0) {
            req_cheat_missiles = true;
        } else if (strcmp(argv[i], "--cheat-invuln") == 0) {
            req_cheat_invuln = true;
        } else if (strcmp(argv[i], "--start-stage") == 0 && i + 1 < argc) {
            req_start_stage = atoi(argv[++i]);
            if (req_start_stage < 0 || req_start_stage > 24) {
                fprintf(stderr, "ERROR: --start-stage must be between 1 and 24 (or 0 for default).\n");
                return 2;
            }
        } else if (strcmp(argv[i], "--cheat-ram") == 0 && i + 1 < argc) {
            if (pending_ram_count >= SKYBURNER_MAX_RAM_CHEATS) {
                fprintf(stderr, "ERROR: too many --cheat-ram codes (max %u).\n", SKYBURNER_MAX_RAM_CHEATS);
                return 2;
            }
            pending_ram_codes[pending_ram_count++] = argv[++i];
        } else if (strcmp(argv[i], "--cheats-file") == 0 && i + 1 < argc) {
            cheats_file_path = argv[++i];
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        } else {
            fprintf(stderr, "Unknown or incomplete argument: %s\n", argv[i]);
            print_usage(argv[0]);
            return 2;
        }
    }

    char err[512];
    SkyburnerInputConfig inp_cfg;
    input_config_set_defaults(&inp_cfg);
    if (controls_config_explicit || file_exists(controls_config_path)) {
        if (!input_config_load_file(controls_config_path, &inp_cfg, err, sizeof(err))) {
            if (controls_config_explicit) {
                fprintf(stderr, "ERROR: %s (%s)\n", err, controls_config_path);
                return 1;
            }
            fprintf(stderr, "WARNING: ignoring malformed %s (%s); using defaults.\n",
                    controls_config_path, err);
            input_config_set_defaults(&inp_cfg);
        }
    }
    if (input_preset) {
        if (!input_config_apply_preset(&inp_cfg, input_preset)) {
            fprintf(stderr, "ERROR: unknown --input-preset '%s' (expected 'default' or 'arcade_triggers').\n",
                    input_preset);
            return 2;
        }
    }
    if (!socd_cli_set) {
        socd_filter = inp_cfg.socd_neutral;
    } else {
        inp_cfg.socd_neutral = socd_filter;
    }

    SkyburnerHostConfig host_cfg;
    host_config_set_defaults(&host_cfg);
    bool persist_settings_enabled = (!headless && !sdl_check && !no_settings);
    if (!no_settings && (settings_config_explicit || (persist_settings_enabled && file_exists(settings_config_path)))) {
        if (!host_config_load_file(settings_config_path, &host_cfg, err, sizeof(err))) {
            if (settings_config_explicit) {
                fprintf(stderr, "ERROR: %s (%s)\n", err, settings_config_path);
                return 1;
            }
            fprintf(stderr, "WARNING: ignoring malformed %s (%s); using defaults.\n",
                    settings_config_path, err);
            host_config_set_defaults(&host_cfg);
        }
    }
    bool has_ext_cli = start_coop_2jets || coop_lives_cli_set ||
        (aspect_cli_set && start_aspect_mode != SB_ASPECT_1_1) ||
        (resolution_cli_set && start_resolution != SB_RES_AUTO) ||
        (wide_static_cli_set && start_wide_static_cam) ||
        (scanlines_cli_set && start_scanlines != SB_SCANLINES_OFF) ||
        start_hud_banner ||
        req_cheat_lives || req_cheat_missiles || req_cheat_invuln ||
        req_start_stage > 0 || pending_ram_count > 0 || cheats_file_path != NULL;

    if (pure_cli_set && (extended_cli_set || has_ext_cli)) {
        fprintf(stderr, "ERROR: --pure cannot be combined with Enhanced options (--enhanced, --extended, --coop-2jets, --aspect != 1:1, --wide-static-camera, --resolution, --scanlines, --hud-overlay, cheats).\n");
        return 2;
    }

    bool mode_cli_explicit = pure_cli_set || extended_cli_set || has_ext_cli ||
                             (play_replay_path != NULL) || (load_state_path != NULL);
    bool show_startup_prompt = (!headless && (!sdl_check || startup_smoke) && !mode_cli_explicit);

    int eff_scale = scale_cli_set ? scale : host_cfg.window_scale;
    bool eff_muted = mute_cli_set ? start_muted : host_cfg.audio_muted;
    bool eff_integer_scale = integer_scale_cli_set ? start_integer_scale : host_cfg.integer_scale;
    bool eff_extended_mode = (pure_cli_set || show_startup_prompt) ? false
        : (extended_cli_set || has_ext_cli ? true : host_cfg.extended_mode);
    if (pure_cli_set) {
        eff_muted = false;
        eff_integer_scale = false;
        socd_filter = false;
        inp_cfg.socd_neutral = false;
        if (!sdl_check) {
            enable_hooks = false;
        }
        rewind_capacity = 0u;
    }
    bool eff_coop_2jets = eff_extended_mode ? (coop_cli_set ? start_coop_2jets : host_cfg.coop_2jets) : false;
    int eff_coop_lives = coop_lives_cli_set ? start_coop_lives : host_cfg.coop_lives_policy;
    SkyburnerAspectMode eff_aspect_mode = eff_extended_mode
        ? (aspect_cli_set ? start_aspect_mode : host_cfg.aspect_mode) : SB_ASPECT_1_1;
    SkyburnerResolutionPreset eff_resolution = eff_extended_mode
        ? (resolution_cli_set ? start_resolution : host_cfg.resolution_preset) : SB_RES_AUTO;
    bool eff_wide_wings = eff_extended_mode
        ? (wide_wings_cli_set ? start_wide_wings : host_cfg.ultrawide_wings) : false;
    bool eff_wide_static_cam = eff_extended_mode
        ? (wide_static_cli_set ? start_wide_static_cam : host_cfg.wide_static_camera) : false;
    SkyburnerScanlineMode eff_scanlines = eff_extended_mode
        ? (scanlines_cli_set ? start_scanlines : host_cfg.scanlines) : SB_SCANLINES_OFF;
    bool eff_hud_banner = eff_extended_mode
        ? (hud_cli_set ? start_hud_banner : host_cfg.hud_banner) : false;
    bool eff_fullscreen = (pure_cli_set || show_startup_prompt) ? false : host_cfg.fullscreen;

    if (print_controls) {
        input_config_print_summary(&inp_cfg);
        return 0;
    }

    if (!rom_path) {
        rom_path = resolve_default_rom();
        if (!rom_path) {
            fprintf(stderr, "ERROR: no ROM specified and default After Burner (Japan) (En).nes was not found.\n");
            print_usage(argv[0]);
            return 2;
        }
    }

    SkyburnerRom rom;
    if (!skyburner_rom_load(rom_path, allow_unverified, &rom, err, sizeof(err))) {
        fprintf(stderr, "ERROR: %s\n", err);
        return 1;
    }

    SkyburnerInputEvent events[256];
    size_t event_count = 0;
    if (input_path) {
        if (!skyburner_input_load_script(input_path, events, 256, &event_count, err, sizeof(err))) {
            fprintf(stderr, "ERROR: %s\n", err);
            skyburner_rom_free(&rom);
            return 1;
        }
    }

    cheats_init();
    coop_init();
    wide_playfield_init();
    if (!skyburner_game_register_hooks(enable_hooks)) {
        fprintf(stderr, "ERROR: failed to validate hook registry.\n");
        skyburner_rom_free(&rom);
        return 1;
    }

    if (!machine_init(&rom, socd_filter, trace_enabled)) {
        fprintf(stderr, "ERROR: failed to initialize runtime machine.\n");
        skyburner_rom_free(&rom);
        return 1;
    }
    skyburner_rom_free(&rom);

    if (cheats_file_path) {
        if (!cheats_load_file(cheats_file_path, err, sizeof(err))) {
            fprintf(stderr, "ERROR: %s\n", err);
            machine_shutdown();
            return 1;
        }
    }
    if ((req_cheat_lives && !cheats_set_infinite_lives(true)) ||
        (req_cheat_missiles && !cheats_set_infinite_missiles(true)) ||
        (req_cheat_invuln && !cheats_set_invulnerable(true)) ||
        (req_start_stage > 0 && !cheats_set_start_stage((uint8_t)req_start_stage))) {
        fprintf(stderr, "ERROR: After Burner cheats require the verified Japan ROM revision.\n");
        machine_shutdown();
        return 1;
    }
    for (size_t i = 0; i < pending_ram_count; ++i) {
        if (!cheats_parse_and_add_ram_code(pending_ram_codes[i], err, sizeof(err))) {
            fprintf(stderr, "ERROR: %s\n", err);
            machine_shutdown();
            return 1;
        }
    }
    coop_set_lives_policy((SkyburnerCoopLivesPolicy)eff_coop_lives);
    if (eff_coop_2jets && !coop_set_enabled(true)) {
        fprintf(stderr, "ERROR: After Burner 2-Jet Co-op [EXT] requires the verified Japan ROM revision.\n");
        machine_shutdown();
        return 1;
    }
    if (should_enable_wide_playfield(eff_extended_mode, eff_aspect_mode, eff_wide_static_cam) &&
        !wide_playfield_set_enabled(true)) {
        fprintf(stderr, "ERROR: 21:9 Static Camera requires the verified Japan ROM revision.\n");
        machine_shutdown();
        return 1;
    }

    if (miss_log_path) {
        machine_miss_log_enable(true);
    }

    if (load_state_path) {
        if (!savestate_load_file(load_state_path, err, sizeof(err))) {
            fprintf(stderr, "ERROR: %s\n", err);
            machine_shutdown();
            return 1;
        }
    }

    SkyburnerReplay loaded_replay = {0};
    bool has_loaded_replay = false;
    if (play_replay_path) {
        if (!replay_load_file(play_replay_path, &loaded_replay, err, sizeof(err))) {
            fprintf(stderr, "ERROR: %s\n", err);
            machine_shutdown();
            return 1;
        }
        has_loaded_replay = true;
    }

    if (headless) {
        bool ok = true;
        if (netplay_selftest) {
            uint32_t np_frames = frames_set ? frames : 240u;
            SkyburnerNetSelfTestResult nres = {0};
            ok = netplay_run_selftest(np_frames, false, &nres, err, sizeof(err));
            if (!ok) {
                fprintf(stderr, "ERROR: netplay self-test failed: %s\n", err);
            } else {
                printf("Netplay Self-Test PASSED (%u frames): converged=%s\n",
                       nres.frames, nres.converged ? "YES" : "NO");
                printf("  Rollbacks          : P0=%u (max=%u) P1=%u (max=%u) dropped=%u sync_ok=%u\n",
                       nres.peer0_rollbacks, nres.peer0_max_depth,
                       nres.peer1_rollbacks, nres.peer1_max_depth,
                       nres.packets_dropped, nres.sync_checks_passed);
                printf("  Reference Digest   : 0x%016llX (fb_crc32=0x%08X)\n",
                       (unsigned long long)nres.ref_digest, nres.ref_fb_crc32);
                printf("  Peer 0 / Peer 1    : 0x%016llX / 0x%016llX (fb=0x%08X / 0x%08X)\n",
                       (unsigned long long)nres.peer0_digest,
                       (unsigned long long)nres.peer1_digest,
                       nres.peer0_fb_crc32, nres.peer1_fb_crc32);
            }
        } else if (has_loaded_replay) {
            uint32_t desync_frame = 0;
            ok = replay_verify_playback(&loaded_replay, trace_enabled, &desync_frame, err, sizeof(err));
            if (!ok) {
                fprintf(stderr, "ERROR: %s\n", err);
            } else {
                printf("Replay verified (%u frames, %u checkpoints, 0 desyncs).\n",
                       loaded_replay.header.frame_count,
                       loaded_replay.header.checkpoint_count);
            }
        } else {
            uint32_t run_frames = frames_set ? frames : 120u;
            SkyburnerReplay rec = {0};
            FrameDumpCtx dump_ctx = {0};
            if (dump_final_dir) {
                dump_ctx.final_fb = (uint32_t *)malloc((size_t)NES_PPU_WIDTH * NES_PPU_HEIGHT * sizeof(uint32_t));
                if (!dump_ctx.final_fb) {
                    fprintf(stderr, "ERROR: out of memory allocating final framebuffer dump.\n");
                    replay_free(&loaded_replay);
                    machine_shutdown();
                    return 1;
                }
            }
            if (dump_frames_path) {
                dump_ctx.jsonl_fp = fopen(dump_frames_path, "w");
                if (!dump_ctx.jsonl_fp) {
                    fprintf(stderr, "ERROR: unable to open --dump-frames output: %s\n", dump_frames_path);
                    free(dump_ctx.final_fb);
                    replay_free(&loaded_replay);
                    machine_shutdown();
                    return 1;
                }
            }
            if (record_replay_path) {
                replay_init(&rec, 60u, socd_filter, enable_hooks);
            }
            for (uint32_t f = 0; f < run_frames; ++f) {
                skyburner_input_apply_frame(&g_sb.input, events, event_count, f);
                uint8_t p1 = g_sb.input.seats[0].raw_buttons;
                uint8_t p2 = g_sb.input.seats[1].raw_buttons;
                dump_ctx.frame_num = f + 1u;
                bool step_ok = (observe_line >= 0)
                    ? machine_step_frame_observed(observe_line, capture_frame_dump_cb, &dump_ctx, 250000u)
                    : machine_step_frame(250000u);
                if (!step_ok) {
                    ok = false;
                    break;
                }
                if (observe_line < 0 && (dump_frames_path || dump_final_dir)) {
                    capture_frame_dump_cb(&dump_ctx);
                }
                if (record_replay_path) {
                    replay_record_frame(&rec, p1, p2, g_sb.stats.frames_executed,
                                        machine_state_digest(), machine_framebuffer_crc32());
                }
            }
            if (dump_ctx.jsonl_fp) {
                fclose(dump_ctx.jsonl_fp);
                dump_ctx.jsonl_fp = NULL;
            }
            if (ok && dump_final_dir && dump_ctx.has_final_snapshot) {
                if (!write_bin_file(dump_final_dir, "ram.bin", dump_ctx.final_ram, sizeof(dump_ctx.final_ram)) ||
                    !write_bin_file(dump_final_dir, "oam.bin", dump_ctx.final_oam, sizeof(dump_ctx.final_oam)) ||
                    !write_bin_file(dump_final_dir, "ciram.bin", dump_ctx.final_ciram, sizeof(dump_ctx.final_ciram)) ||
                    !write_bin_file(dump_final_dir, "palette.bin", dump_ctx.final_pal, sizeof(dump_ctx.final_pal)) ||
                    (dump_ctx.final_fb && !write_bin_file(dump_final_dir, "fb.bin", dump_ctx.final_fb,
                                                          (size_t)NES_PPU_WIDTH * NES_PPU_HEIGHT * sizeof(uint32_t)))) {
                    fprintf(stderr, "ERROR: failed writing binary state dumps to %s\n", dump_final_dir);
                    ok = false;
                }
            }
            free(dump_ctx.final_fb);
            dump_ctx.final_fb = NULL;
            if (record_replay_path && ok) {
                replay_finalize(&rec, g_sb.stats.frames_executed,
                                machine_state_digest(), machine_framebuffer_crc32());
                if (!replay_save_file(&rec, record_replay_path, err, sizeof(err))) {
                    fprintf(stderr, "ERROR: %s\n", err);
                    ok = false;
                }
            }
            replay_free(&rec);
        }

        if (ok && save_state_path) {
            if (!savestate_save_file(save_state_path, err, sizeof(err))) {
                fprintf(stderr, "ERROR: %s\n", err);
                ok = false;
            }
        }

        if (miss_log_path) {
            size_t miss_cnt = 0;
            if (!machine_miss_log_write(miss_log_path, &miss_cnt)) {
                fprintf(stderr, "ERROR: failed to write miss log to %s\n", miss_log_path);
                ok = false;
            } else {
                printf("Miss log saved (%zu unique seeds) -> %s\n", miss_cnt, miss_log_path);
            }
        }

        print_report(ok, eff_extended_mode, enable_hooks, socd_filter, trace_enabled,
                     eff_aspect_mode, eff_resolution);
        replay_free(&loaded_replay);
        machine_shutdown();
        return ok ? 0 : 1;
    }

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) {
        fprintf(stderr, "ERROR: SDL_Init failed: %s\n", SDL_GetError());
        replay_free(&loaded_replay);
        machine_shutdown();
        return 1;
    }

    Sdl3Window win;
    if (!sdl3_window_create(&win, "SkyBurner - After Burner (SDL3)", eff_scale)) {
        SDL_Quit();
        replay_free(&loaded_replay);
        machine_shutdown();
        return 1;
    }
    if (!show_startup_prompt &&
        (eff_resolution != SB_RES_AUTO || (eff_extended_mode && eff_aspect_mode != SB_ASPECT_1_1))) {
        sdl3_window_apply_resolution_for_aspect(&win, eff_resolution, eff_aspect_mode, eff_scale, eff_extended_mode);
    }
    if (eff_fullscreen && !sdl_check) {
        sdl3_window_toggle_fullscreen(&win);
    }

    Sdl3Video vid;
    if (!sdl3_video_init(&vid, &win)) {
        sdl3_window_destroy(&win);
        SDL_Quit();
        replay_free(&loaded_replay);
        machine_shutdown();
        return 1;
    }
    sdl3_video_set_wide_static_camera(&vid, eff_wide_static_cam);
    sdl3_video_set_extended_mode(&vid, eff_extended_mode);
    if (eff_integer_scale) sdl3_video_set_integer_scale(&vid, true);
    if (eff_aspect_mode != SB_ASPECT_1_1) sdl3_video_set_aspect_mode(&vid, eff_aspect_mode);
    sdl3_video_set_ultrawide_wings(&vid, eff_wide_wings);
    if (eff_scanlines != SB_SCANLINES_OFF) sdl3_video_set_scanlines(&vid, eff_scanlines);

    Sdl3Overlay overlay;
    sdl3_overlay_init(&overlay, vid.renderer);

    Sdl3Audio aud;
    bool audio_ok = sdl3_audio_init(&aud, NES_APU_SAMPLE_RATE, eff_muted);
    if (sdl_check && !audio_ok) {
        fprintf(stderr, "ERROR: SDL3 audio stream failed during --sdl-check.\n");
        sdl3_overlay_destroy(&overlay);
        sdl3_video_destroy(&vid);
        sdl3_window_destroy(&win);
        SDL_Quit();
        replay_free(&loaded_replay);
        machine_shutdown();
        return 1;
    }

    Sdl3Input inp;
    sdl3_input_init(&inp, &inp_cfg);

    SkyburnerMenuState menu;
    menu_state_init(&menu);
    bool hud_banner = eff_hud_banner;

    SkyburnerRewind rw = {0};
    if (!sdl_check && !pure_cli_set && !show_startup_prompt && rewind_capacity > 0u) {
        if (!rewind_init(&rw, rewind_capacity, rewind_stride)) {
            fprintf(stderr, "WARNING: failed allocating rewind ring buffer (%zu slots); rewind disabled.\n",
                    rewind_capacity);
        }
    }
    if (show_startup_prompt) {
        menu_state_open_startup(&menu, 1);
    } else if (pure_cli_set) {
        menu_state_lock_pure(&menu, true);
    }

    SkyburnerReplay live_rec = {0};
    bool recording_live = false;
    const char *live_replay_out = record_replay_path ? record_replay_path : "skyburner_replay.sbr";
    char status_msg[128] = "";
    if (record_replay_path) {
        replay_init(&live_rec, 60u, socd_filter, enable_hooks);
        recording_live = true;
    }
    if (has_loaded_replay) {
        machine_reset(loaded_replay.header.socd_neutral != 0, trace_enabled);
        rewind_clear(&rw);
    }

    update_window_title(&win, &menu, &rw, &vid, eff_extended_mode, false, eff_muted,
                        skyburner_game_hooks_enabled(), cheats_any_active() || coop_is_enabled(),
                        recording_live, has_loaded_replay, false, status_msg);

    uint32_t max_frames = sdl_check ? (frames_set ? frames : 15u) : (frames_set ? frames : 0u);
    bool paused = false;
    bool ok = true;
    const uint64_t frame_ns = 16639267ULL; /* ~60.0988 Hz NTSC */
    uint64_t next_tick = SDL_GetTicksNS();
    uint32_t rendered = 0;
    uint32_t replay_idx = 0;
    uint8_t prev_hud_stage = 0;
    uint8_t prev_hud_lives = 0;
    bool prev_rewinding = false;

    while (ok) {
        Sdl3HostActions actions = {0};
        sdl3_input_process_events(&inp, &menu, &actions);
        bool title_dirty = false;
        bool refresh_slots_compat = false;

        if (actions.quit_requested) break;

        if (sdl_check && startup_smoke) {
            if (rendered == 2u && (!menu.startup_prompt || menu.startup_cursor != 1)) {
                fprintf(stderr, "[startup-smoke] expected startup prompt active on Enhanced cursor (1) at frame 2\n");
                ok = false;
                break;
            } else if (rendered == 3u) {
                menu_state_handle_nav(&menu, SB_MENU_NAV_UP);
                if (menu.startup_cursor != 0) {
                    fprintf(stderr, "[startup-smoke] expected cursor 0 after UP\n");
                    ok = false;
                    break;
                }
            } else if (rendered == 4u) {
                menu_state_handle_nav(&menu, SB_MENU_NAV_DOWN);
                if (menu.startup_cursor != 1) {
                    fprintf(stderr, "[startup-smoke] expected cursor 1 after DOWN\n");
                    ok = false;
                    break;
                }
            } else if (rendered == 5u) {
                menu_state_handle_nav(&menu, SB_MENU_NAV_UP);
                actions.menu_nav[actions.menu_nav_count++] = SB_MENU_NAV_CONFIRM;
            } else if (rendered == 6u) {
                if (!menu.locked_pure || menu.startup_prompt || menu.open ||
                    rw.enabled || eff_extended_mode || wide_playfield_is_enabled() ||
                    cheats_config_hash() != 0u) {
                    fprintf(stderr, "[startup-smoke] Pure lockout invariant failed at frame 6\n");
                    ok = false;
                    break;
                }
                SkyburnerMenuCmd blocked = menu_state_handle_nav(&menu, SB_MENU_NAV_TOGGLE);
                if (menu.open || blocked.type != SB_MENU_CMD_NONE) {
                    fprintf(stderr, "[startup-smoke] Pure mode must block F1/menu toggle\n");
                    ok = false;
                    break;
                }
            } else if (rendered == 7u) {
                menu_state_open_startup(&menu, 1);
                actions.menu_nav[actions.menu_nav_count++] = SB_MENU_NAV_CONFIRM;
            } else if (rendered == 8u) {
                if (menu.locked_pure || !eff_extended_mode || !wide_playfield_is_enabled() ||
                    vid.aspect_mode != SB_ASPECT_21_9 || vid.logical_w != SKYBURNER_WIDE_WIDTH ||
                    vid.game_x != 0 || vid.game_w != SKYBURNER_WIDE_WIDTH) {
                    fprintf(stderr, "[startup-smoke] Enhanced 21:9 Static Cam selection failed at frame 8\n");
                    ok = false;
                    break;
                }
                actions.menu_nav[actions.menu_nav_count++] = SB_MENU_NAV_TOGGLE;
            } else if (rendered == 9u) {
                if (!menu.open) {
                    fprintf(stderr, "[startup-smoke] Enhanced menu failed to open at frame 9\n");
                    ok = false;
                    break;
                }
                actions.menu_nav[actions.menu_nav_count++] = SB_MENU_NAV_BACK;
            }
        }

        if (actions.bind_captured) {
            menu.capturing_bind = false;
            inp_cfg = inp.config;
            if (!input_config_save_file(&inp.config, controls_config_path, err, sizeof(err))) {
                fprintf(stderr, "[input_config] %s\n", err);
            }
            menu_state_set_status(&menu, actions.bind_notice);
            snprintf(status_msg, sizeof(status_msg), "%s", actions.bind_notice);
            title_dirty = true;
        } else if (actions.bind_cancelled) {
            menu.capturing_bind = false;
            menu_state_set_status(&menu, actions.bind_notice);
            title_dirty = true;
        } else if (actions.bind_notice[0]) {
            menu_state_set_status(&menu, actions.bind_notice);
        }

        for (int n = 0; n < actions.menu_nav_count && ok; ++n) {
            bool was_open = menu.open;
            SkyburnerMenuCmd cmd = menu_state_handle_nav(&menu, actions.menu_nav[n]);
            if (!was_open && menu.open) {
                sdl3_overlay_refresh_all_slots(&overlay, vid.renderer, save_state_path);
                if (audio_ok) sdl3_audio_clear(&aud);
                title_dirty = true;
            } else if (was_open && !menu.open) {
                title_dirty = true;
            }

            switch (cmd.type) {
            case SB_MENU_CMD_CLOSE:
                title_dirty = true;
                break;
            case SB_MENU_CMD_SELECT_PURE:
                enter_locked_pure_mode(&eff_extended_mode, &enable_hooks, &socd_filter,
                                       &paused, &hud_banner, &menu, &rw, &win, &vid);
                if (g_sb.stats.frames_executed > 0u) {
                    machine_reset(false, trace_enabled);
                }
                status_msg[0] = '\0';
                menu_state_set_status(&menu, "");
                title_dirty = true;
                break;
            case SB_MENU_CMD_SELECT_ENHANCED:
                apply_enhanced_mode_settings(&eff_extended_mode, &socd_filter, &inp_cfg,
                                             &host_cfg, sdl_check, rewind_capacity, rewind_stride,
                                             &rw, &menu, &win, &vid, &aud, audio_ok, &hud_banner);
                snprintf(status_msg, sizeof(status_msg), "Enhanced Mode (F1/L1+R1 Menu)");
                menu_state_set_status(&menu, status_msg);
                title_dirty = true;
                break;
            case SB_MENU_CMD_TOGGLE_EXTENDED_MODE: {
                bool next_ext = !eff_extended_mode;
                if (!next_ext) {
                    enter_locked_pure_mode(&eff_extended_mode, &enable_hooks, &socd_filter,
                                           &paused, &hud_banner, &menu, &rw, &win, &vid);
                    if (persist_settings_enabled) {
                        host_cfg.extended_mode = false;
                        host_cfg.coop_2jets = false;
                        if (!host_config_save_file(&host_cfg, settings_config_path, err, sizeof(err))) {
                            fprintf(stderr, "[host_config] %s\n", err);
                        }
                    }
                    status_msg[0] = '\0';
                    menu_state_set_status(&menu, "");
                } else {
                    apply_enhanced_mode_settings(&eff_extended_mode, &socd_filter, &inp_cfg,
                                                 &host_cfg, sdl_check, rewind_capacity, rewind_stride,
                                                 &rw, &menu, &win, &vid, &aud, audio_ok, &hud_banner);
                    persist_host_settings(persist_settings_enabled, settings_config_path, &host_cfg,
                                          eff_extended_mode, &win, &vid, &aud, audio_ok, hud_banner);
                    snprintf(status_msg, sizeof(status_msg), "Run Mode: Enhanced");
                    menu_state_set_status(&menu, status_msg);
                }
                refresh_slots_compat = true;
                title_dirty = true;
                break;
            }
            case SB_MENU_CMD_RESET_MACHINE:
                actions.request_reset = true;
                menu_state_open(&menu, false);
                break;
            case SB_MENU_CMD_SAVE_SLOT: {
                char spath[256];
                menu_state_slot_path(cmd.arg, save_state_path, spath, sizeof(spath));
                if (savestate_save_file(spath, err, sizeof(err))) {
                    sdl3_overlay_refresh_slot(&overlay, vid.renderer, cmd.arg, spath);
                    snprintf(status_msg, sizeof(status_msg), "Saved Slot %d", cmd.arg);
                } else {
                    snprintf(status_msg, sizeof(status_msg), "%.90s", err);
                }
                menu_state_set_status(&menu, status_msg);
                title_dirty = true;
                break;
            }
            case SB_MENU_CMD_LOAD_SLOT: {
                char spath[256];
                menu_state_slot_path(cmd.arg, save_state_path, spath, sizeof(spath));
                if (savestate_load_file(spath, err, sizeof(err))) {
                    rewind_clear(&rw);
                    if (audio_ok) sdl3_audio_clear(&aud);
                    snprintf(status_msg, sizeof(status_msg), "Loaded Slot %d", cmd.arg);
                    menu_state_set_status(&menu, status_msg);
                    menu_state_open(&menu, false);
                } else {
                    snprintf(status_msg, sizeof(status_msg), "%.90s", err);
                    menu_state_set_status(&menu, status_msg);
                }
                title_dirty = true;
                break;
            }
            case SB_MENU_CMD_TOGGLE_PAUSE:
                actions.toggle_pause = true;
                break;
            case SB_MENU_CMD_TOGGLE_REPLAY_REC:
                actions.toggle_replay_record = true;
                break;
            case SB_MENU_CMD_QUIT:
                actions.quit_requested = true;
                break;
            case SB_MENU_CMD_TOGGLE_COOP_2JETS:
                if (!eff_extended_mode) {
                    snprintf(status_msg, sizeof(status_msg), "Switch to Extended Mode first");
                } else if (coop_set_enabled(!coop_is_enabled())) {
                    persist_host_settings(persist_settings_enabled, settings_config_path, &host_cfg,
                                          eff_extended_mode, &win, &vid, &aud, audio_ok, hud_banner);
                    snprintf(status_msg, sizeof(status_msg), "2-Jet Co-op [EXT]: %s",
                             coop_is_enabled() ? "ON" : "OFF");
                    refresh_slots_compat = true;
                    title_dirty = true;
                } else {
                    snprintf(status_msg, sizeof(status_msg), "2-Jet Co-op requires Japan ROM");
                }
                menu_state_set_status(&menu, status_msg);
                break;
            case SB_MENU_CMD_CYCLE_COOP_LIVES:
                if (!eff_extended_mode) {
                    snprintf(status_msg, sizeof(status_msg), "Switch to Extended Mode first");
                } else {
                    SkyburnerCoopLivesPolicy next_lp = (coop_get_lives_policy() == SB_COOP_LIVES_SHARED)
                        ? SB_COOP_LIVES_INDEPENDENT : SB_COOP_LIVES_SHARED;
                    coop_set_lives_policy(next_lp);
                    persist_host_settings(persist_settings_enabled, settings_config_path, &host_cfg,
                                          eff_extended_mode, &win, &vid, &aud, audio_ok, hud_banner);
                    snprintf(status_msg, sizeof(status_msg), "Co-op Lives: %s",
                             host_config_coop_lives_key((int)next_lp));
                    refresh_slots_compat = true;
                }
                menu_state_set_status(&menu, status_msg);
                break;
            case SB_MENU_CMD_TOGGLE_INVULN:
                if (!eff_extended_mode) {
                    snprintf(status_msg, sizeof(status_msg), "Switch to Extended Mode first");
                    menu_state_set_status(&menu, status_msg);
                } else {
                    actions.toggle_cheat_invuln = true;
                    refresh_slots_compat = true;
                }
                break;
            case SB_MENU_CMD_TOGGLE_LIVES:
                if (!eff_extended_mode) {
                    snprintf(status_msg, sizeof(status_msg), "Switch to Extended Mode first");
                    menu_state_set_status(&menu, status_msg);
                } else {
                    actions.toggle_cheat_lives = true;
                    refresh_slots_compat = true;
                }
                break;
            case SB_MENU_CMD_TOGGLE_MISSILES:
                if (!eff_extended_mode) {
                    snprintf(status_msg, sizeof(status_msg), "Switch to Extended Mode first");
                    menu_state_set_status(&menu, status_msg);
                } else {
                    actions.toggle_cheat_missiles = true;
                    refresh_slots_compat = true;
                }
                break;
            case SB_MENU_CMD_STEP_START_STAGE:
                if (!eff_extended_mode) {
                    snprintf(status_msg, sizeof(status_msg), "Switch to Extended Mode first");
                    menu_state_set_status(&menu, status_msg);
                } else {
                    actions.stage_select_delta += cmd.arg;
                    refresh_slots_compat = true;
                }
                break;
            case SB_MENU_CMD_TOGGLE_HOOKS:
                actions.toggle_hooks = true;
                break;
            case SB_MENU_CMD_APPLY_STAGE_RESET:
                if (!eff_extended_mode) {
                    snprintf(status_msg, sizeof(status_msg), "Switch to Extended Mode first");
                    menu_state_set_status(&menu, status_msg);
                } else {
                    actions.request_reset = true;
                    menu_state_open(&menu, false);
                }
                break;
            case SB_MENU_CMD_CLEAR_CHEATS:
                cheats_init();
                coop_set_enabled(false);
                persist_host_settings(persist_settings_enabled, settings_config_path, &host_cfg,
                                      eff_extended_mode, &win, &vid, &aud, audio_ok, hud_banner);
                snprintf(status_msg, sizeof(status_msg), "All Cheats & Co-op Disabled");
                menu_state_set_status(&menu, status_msg);
                refresh_slots_compat = true;
                title_dirty = true;
                break;
            case SB_MENU_CMD_START_BIND_ACTION:
                title_dirty = true;
                break;
            case SB_MENU_CMD_CYCLE_PRESET: {
                const char *next_preset = (strcmp(inp.config.profile_name, "arcade_triggers") == 0)
                    ? "default" : "arcade_triggers";
                if (input_config_apply_preset(&inp_cfg, next_preset)) {
                    inp_cfg.socd_neutral = socd_filter;
                    sdl3_input_apply_config(&inp, &inp_cfg);
                    input_config_save_file(&inp.config, controls_config_path, err, sizeof(err));
                    snprintf(status_msg, sizeof(status_msg), "Preset: %s", next_preset);
                    menu_state_set_status(&menu, status_msg);
                    title_dirty = true;
                }
                break;
            }
            case SB_MENU_CMD_STEP_DEADZONE: {
                int pct = (int)(inp.config.players[0].analog_deadzone * 100.0f + 0.5f);
                pct += cmd.arg * 5;
                if (pct < 5) pct = 5;
                if (pct > 85) pct = 85;
                float dz = (float)pct / 100.0f;
                inp_cfg.players[0].analog_deadzone = dz;
                inp_cfg.players[1].analog_deadzone = dz;
                sdl3_input_apply_config(&inp, &inp_cfg);
                input_config_save_file(&inp.config, controls_config_path, err, sizeof(err));
                snprintf(status_msg, sizeof(status_msg), "Deadzone: %.2f", (double)dz);
                menu_state_set_status(&menu, status_msg);
                break;
            }
            case SB_MENU_CMD_TOGGLE_SOCD:
                socd_filter = !socd_filter;
                g_sb.input.socd_neutral = socd_filter;
                inp_cfg.socd_neutral = socd_filter;
                sdl3_input_apply_config(&inp, &inp_cfg);
                input_config_save_file(&inp.config, controls_config_path, err, sizeof(err));
                snprintf(status_msg, sizeof(status_msg), "SOCD Neutral: %s",
                         socd_filter ? "ON" : "OFF");
                menu_state_set_status(&menu, status_msg);
                refresh_slots_compat = true;
                break;
            case SB_MENU_CMD_RESET_CONTROLS:
                actions.reset_controls = true;
                break;
            case SB_MENU_CMD_TOGGLE_INTEGER_SCALE:
                actions.toggle_integer_scale = true;
                break;
            case SB_MENU_CMD_CYCLE_ASPECT: {
                if (!eff_extended_mode) {
                    snprintf(status_msg, sizeof(status_msg), "Switch to Extended Mode first");
                } else {
                    int next_am = ((int)vid.aspect_mode + cmd.arg + (int)SB_ASPECT_COUNT)
                                  % (int)SB_ASPECT_COUNT;
                    sdl3_video_set_aspect_mode(&vid, (SkyburnerAspectMode)next_am);
                    wide_playfield_set_enabled(should_enable_wide_playfield(
                        eff_extended_mode, vid.aspect_mode, vid.wide_static_camera));
                    if (win.res_preset == SB_RES_AUTO) {
                        sdl3_window_apply_resolution_for_aspect(&win, win.res_preset, vid.aspect_mode,
                                                                win.scale, eff_extended_mode);
                    }
                    persist_host_settings(persist_settings_enabled, settings_config_path, &host_cfg,
                                          eff_extended_mode, &win, &vid, &aud, audio_ok, hud_banner);
                    snprintf(status_msg, sizeof(status_msg), "Aspect: %s",
                             menu_state_aspect_label(vid.aspect_mode));
                    refresh_slots_compat = true;
                    title_dirty = true;
                }
                menu_state_set_status(&menu, status_msg);
                break;
            }
            case SB_MENU_CMD_CYCLE_RESOLUTION: {
                if (!eff_extended_mode) {
                    snprintf(status_msg, sizeof(status_msg), "Switch to Extended Mode first");
                } else {
                    int next_res = ((int)win.res_preset + cmd.arg + (int)SB_RES_COUNT)
                                   % (int)SB_RES_COUNT;
                    sdl3_window_apply_resolution_for_aspect(&win, (SkyburnerResolutionPreset)next_res,
                                                            vid.aspect_mode, win.scale, eff_extended_mode);
                    persist_host_settings(persist_settings_enabled, settings_config_path, &host_cfg,
                                          eff_extended_mode, &win, &vid, &aud, audio_ok, hud_banner);
                    snprintf(status_msg, sizeof(status_msg), "Resolution: %s",
                             menu_state_resolution_label(win.res_preset));
                    title_dirty = true;
                }
                menu_state_set_status(&menu, status_msg);
                break;
            }
            case SB_MENU_CMD_TOGGLE_WIDE_STATIC_CAM:
                if (!eff_extended_mode) {
                    snprintf(status_msg, sizeof(status_msg), "Switch to Extended Mode first");
                } else {
                    bool next_ws = !vid.wide_static_camera;
                    sdl3_video_set_wide_static_camera(&vid, next_ws);
                    wide_playfield_set_enabled(should_enable_wide_playfield(
                        eff_extended_mode, vid.aspect_mode, next_ws));
                    persist_host_settings(persist_settings_enabled, settings_config_path, &host_cfg,
                                          eff_extended_mode, &win, &vid, &aud, audio_ok, hud_banner);
                    snprintf(status_msg, sizeof(status_msg), "21:9 Static Cam: %s",
                             next_ws ? "ON" : "OFF");
                    refresh_slots_compat = true;
                    title_dirty = true;
                }
                menu_state_set_status(&menu, status_msg);
                break;
            case SB_MENU_CMD_TOGGLE_WIDE_WINGS:
                if (!eff_extended_mode) {
                    snprintf(status_msg, sizeof(status_msg), "Switch to Extended Mode first");
                } else {
                    sdl3_video_set_ultrawide_wings(&vid, !vid.ultrawide_wings);
                    persist_host_settings(persist_settings_enabled, settings_config_path, &host_cfg,
                                          eff_extended_mode, &win, &vid, &aud, audio_ok, hud_banner);
                    snprintf(status_msg, sizeof(status_msg), "Wide Wings: %s",
                             vid.ultrawide_wings ? "ON" : "OFF");
                }
                menu_state_set_status(&menu, status_msg);
                break;
            case SB_MENU_CMD_CYCLE_SCANLINES: {
                if (!eff_extended_mode) {
                    snprintf(status_msg, sizeof(status_msg), "Switch to Extended Mode first");
                } else {
                    int next_sl = ((int)vid.scanlines + cmd.arg + (int)SB_SCANLINES_COUNT)
                                  % (int)SB_SCANLINES_COUNT;
                    sdl3_video_set_scanlines(&vid, (SkyburnerScanlineMode)next_sl);
                    persist_host_settings(persist_settings_enabled, settings_config_path, &host_cfg,
                                          eff_extended_mode, &win, &vid, &aud, audio_ok, hud_banner);
                    snprintf(status_msg, sizeof(status_msg), "Scanlines: %s",
                             menu_state_scanline_label(vid.scanlines));
                }
                menu_state_set_status(&menu, status_msg);
                break;
            }
            case SB_MENU_CMD_TOGGLE_FULLSCREEN:
                actions.toggle_fullscreen = true;
                break;
            case SB_MENU_CMD_TOGGLE_MUTE:
                actions.toggle_mute = true;
                break;
            case SB_MENU_CMD_TOGGLE_HUD_BANNER:
                if (!eff_extended_mode) {
                    snprintf(status_msg, sizeof(status_msg), "Switch to Extended Mode first");
                } else {
                    hud_banner = !hud_banner;
                    persist_host_settings(persist_settings_enabled, settings_config_path, &host_cfg,
                                          eff_extended_mode, &win, &vid, &aud, audio_ok, hud_banner);
                    snprintf(status_msg, sizeof(status_msg), "Mini HUD: %s", hud_banner ? "ON" : "OFF");
                }
                menu_state_set_status(&menu, status_msg);
                break;
            case SB_MENU_CMD_CLEAR_REWIND:
                rewind_clear(&rw);
                snprintf(status_msg, sizeof(status_msg), "Rewind Buffer Cleared");
                menu_state_set_status(&menu, status_msg);
                break;
            case SB_MENU_CMD_RESET_DISPLAY: {
                bool keep_ext = eff_extended_mode;
                host_config_set_defaults(&host_cfg);
                host_cfg.extended_mode = keep_ext;
                if (win.fullscreen) sdl3_window_toggle_fullscreen(&win);
                coop_set_enabled(false);
                cheats_init();
                wide_playfield_set_enabled(should_enable_wide_playfield(
                    keep_ext, host_cfg.aspect_mode, host_cfg.wide_static_camera));
                sdl3_window_apply_resolution_for_aspect(&win, host_cfg.resolution_preset,
                                                        host_cfg.aspect_mode, host_cfg.window_scale, keep_ext);
                sdl3_video_set_integer_scale(&vid, host_cfg.integer_scale);
                sdl3_video_set_aspect_mode(&vid, host_cfg.aspect_mode);
                sdl3_video_set_ultrawide_wings(&vid, host_cfg.ultrawide_wings);
                sdl3_video_set_wide_static_camera(&vid, host_cfg.wide_static_camera);
                sdl3_video_set_scanlines(&vid, host_cfg.scanlines);
                sdl3_video_set_extended_mode(&vid, keep_ext);
                if (audio_ok) sdl3_audio_set_muted(&aud, host_cfg.audio_muted);
                hud_banner = host_cfg.hud_banner;
                persist_host_settings(persist_settings_enabled, settings_config_path, &host_cfg,
                                      keep_ext, &win, &vid, &aud, audio_ok, hud_banner);
                snprintf(status_msg, sizeof(status_msg), "Display Defaults Restored (21:9)");
                menu_state_set_status(&menu, status_msg);
                refresh_slots_compat = true;
                title_dirty = true;
                break;
            }
            default:
                break;
            }
        }

        if (actions.quit_requested) break;
        if (actions.reset_controls) {
            input_config_set_defaults(&inp_cfg);
            inp_cfg.socd_neutral = socd_filter;
            sdl3_input_apply_config(&inp, &inp_cfg);
            if (input_config_save_file(&inp.config, controls_config_path, err, sizeof(err))) {
                snprintf(status_msg, sizeof(status_msg), "Controls Reset to Defaults");
            } else {
                snprintf(status_msg, sizeof(status_msg), "Controls Reset (Unsaved)");
            }
            menu_state_set_status(&menu, status_msg);
            title_dirty = true;
        }
        if (actions.toggle_pause) {
            paused = !paused;
            snprintf(status_msg, sizeof(status_msg), "Paused: %s", paused ? "ON" : "OFF");
            menu_state_set_status(&menu, status_msg);
            title_dirty = true;
        }
        if (actions.toggle_fullscreen) {
            sdl3_window_toggle_fullscreen(&win);
            persist_host_settings(persist_settings_enabled, settings_config_path, &host_cfg,
                                  eff_extended_mode, &win, &vid, &aud, audio_ok, hud_banner);
            snprintf(status_msg, sizeof(status_msg), "Fullscreen: %s", win.fullscreen ? "ON" : "OFF");
            menu_state_set_status(&menu, status_msg);
        }
        if (actions.toggle_integer_scale) {
            sdl3_video_set_integer_scale(&vid, !vid.integer_scale);
            persist_host_settings(persist_settings_enabled, settings_config_path, &host_cfg,
                                  eff_extended_mode, &win, &vid, &aud, audio_ok, hud_banner);
            snprintf(status_msg, sizeof(status_msg), "Integer Scale: %s",
                     vid.integer_scale ? "ON" : "OFF");
            menu_state_set_status(&menu, status_msg);
        }
        if (actions.toggle_mute && audio_ok) {
            sdl3_audio_set_muted(&aud, !aud.muted);
            persist_host_settings(persist_settings_enabled, settings_config_path, &host_cfg,
                                  eff_extended_mode, &win, &vid, &aud, audio_ok, hud_banner);
            snprintf(status_msg, sizeof(status_msg), "Audio Mute: %s", aud.muted ? "ON" : "OFF");
            menu_state_set_status(&menu, status_msg);
            title_dirty = true;
        }
        if (actions.toggle_hooks) {
            skyburner_game_set_hooks_enabled(!skyburner_game_hooks_enabled());
            snprintf(status_msg, sizeof(status_msg), "Telemetry Hooks: %s",
                     skyburner_game_hooks_enabled() ? "ON" : "OFF");
            menu_state_set_status(&menu, status_msg);
            title_dirty = true;
        }
        if (actions.toggle_cheat_invuln) {
            if (!eff_extended_mode) {
                snprintf(status_msg, sizeof(status_msg), "Switch to Extended Mode first");
            } else {
                const SkyburnerCheatConfig *cc = cheats_get_config();
                if (cheats_set_invulnerable(!cc->invulnerable)) {
                    snprintf(status_msg, sizeof(status_msg), "Invuln %s",
                             cc->invulnerable ? "ON" : "OFF");
                } else {
                    snprintf(status_msg, sizeof(status_msg), "Cheats require verified ROM");
                }
            }
            menu_state_set_status(&menu, status_msg);
            refresh_slots_compat = true;
            title_dirty = true;
        }
        if (actions.toggle_cheat_lives) {
            if (!eff_extended_mode) {
                snprintf(status_msg, sizeof(status_msg), "Switch to Extended Mode first");
            } else {
                const SkyburnerCheatConfig *cc = cheats_get_config();
                if (cheats_set_infinite_lives(!cc->infinite_lives)) {
                    snprintf(status_msg, sizeof(status_msg), "Inf Lives %s",
                             cc->infinite_lives ? "ON" : "OFF");
                } else {
                    snprintf(status_msg, sizeof(status_msg), "Cheats require verified ROM");
                }
            }
            menu_state_set_status(&menu, status_msg);
            refresh_slots_compat = true;
            title_dirty = true;
        }
        if (actions.toggle_cheat_missiles) {
            if (!eff_extended_mode) {
                snprintf(status_msg, sizeof(status_msg), "Switch to Extended Mode first");
            } else {
                const SkyburnerCheatConfig *cc = cheats_get_config();
                if (cheats_set_infinite_missiles(!cc->infinite_missiles)) {
                    snprintf(status_msg, sizeof(status_msg), "Inf Missiles %s",
                             cc->infinite_missiles ? "ON" : "OFF");
                } else {
                    snprintf(status_msg, sizeof(status_msg), "Cheats require verified ROM");
                }
            }
            menu_state_set_status(&menu, status_msg);
            refresh_slots_compat = true;
            title_dirty = true;
        }
        if (actions.stage_select_delta != 0) {
            if (!eff_extended_mode) {
                snprintf(status_msg, sizeof(status_msg), "Switch to Extended Mode first");
            } else {
                int cur = (int)cheats_get_config()->start_stage;
                int nxt = cur + actions.stage_select_delta;
                if (nxt < 0) nxt = 24;
                if (nxt > 24) nxt = 0;
                if (cheats_set_start_stage((uint8_t)nxt)) {
                    if (nxt == 0) {
                        snprintf(status_msg, sizeof(status_msg), "Start Stage: Default");
                    } else {
                        snprintf(status_msg, sizeof(status_msg), "Start Stage: %d (Reset F5)", nxt);
                    }
                }
            }
            menu_state_set_status(&menu, status_msg);
            refresh_slots_compat = true;
            title_dirty = true;
        }
        if (actions.request_reset) {
            skyburner_game_reset_telemetry();
            machine_reset(socd_filter, trace_enabled);
            rewind_clear(&rw);
            replay_idx = 0;
            snprintf(status_msg, sizeof(status_msg), "Reset");
            menu_state_set_status(&menu, status_msg);
            title_dirty = true;
        }
        if (actions.request_save_state) {
            char spath[256];
            menu_state_slot_path(menu.selected_slot, save_state_path, spath, sizeof(spath));
            if (savestate_save_file(spath, err, sizeof(err))) {
                sdl3_overlay_refresh_slot(&overlay, vid.renderer, menu.selected_slot, spath);
                snprintf(status_msg, sizeof(status_msg), "Saved Slot %d", menu.selected_slot);
            } else {
                snprintf(status_msg, sizeof(status_msg), "Save Failed");
                fprintf(stderr, "[savestate] %s\n", err);
            }
            menu_state_set_status(&menu, status_msg);
            title_dirty = true;
        }
        if (actions.request_load_state) {
            char spath[256];
            menu_state_slot_path(menu.selected_slot, save_state_path, spath, sizeof(spath));
            if (savestate_load_file(spath, err, sizeof(err))) {
                rewind_clear(&rw);
                if (audio_ok) sdl3_audio_clear(&aud);
                snprintf(status_msg, sizeof(status_msg), "Loaded Slot %d", menu.selected_slot);
            } else {
                snprintf(status_msg, sizeof(status_msg), "Load Failed");
                fprintf(stderr, "[savestate] %s\n", err);
            }
            menu_state_set_status(&menu, status_msg);
            title_dirty = true;
        }
        if (actions.toggle_replay_record && !has_loaded_replay) {
            if (!recording_live) {
                replay_free(&live_rec);
                replay_init(&live_rec, 60u, socd_filter, skyburner_game_hooks_enabled());
                machine_reset(socd_filter, trace_enabled);
                rewind_clear(&rw);
                recording_live = true;
                snprintf(status_msg, sizeof(status_msg), "Recording Replay");
            } else {
                replay_finalize(&live_rec, g_sb.stats.frames_executed,
                                machine_state_digest(), machine_framebuffer_crc32());
                if (replay_save_file(&live_rec, live_replay_out, err, sizeof(err))) {
                    snprintf(status_msg, sizeof(status_msg), "Replay Saved (%u frames)",
                             live_rec.header.frame_count);
                } else {
                    snprintf(status_msg, sizeof(status_msg), "Replay Save Failed");
                    fprintf(stderr, "[replay] %s\n", err);
                }
                replay_free(&live_rec);
                recording_live = false;
            }
            menu_state_set_status(&menu, status_msg);
            title_dirty = true;
        }

        if (menu.open && refresh_slots_compat) {
            sdl3_overlay_refresh_all_slots(&overlay, vid.renderer, save_state_path);
        }

        bool rewinding_now = false;
        if (!paused && !menu.open && !menu.startup_prompt) {
            if (actions.rewind_held && !has_loaded_replay) {
                if (recording_live) {
                    snprintf(status_msg, sizeof(status_msg), "Rewind disabled during REC");
                    title_dirty = true;
                } else if (rw.enabled) {
                    rewinding_now = true;
                    if (rewind_count(&rw) > 0 && rewind_pop_and_restore(&rw, err, sizeof(err))) {
                        if (audio_ok) sdl3_audio_clear(&aud);
                    }
                    title_dirty = true;
                }
            }

            if (!rewinding_now) {
                uint8_t p1 = 0, p2 = 0;
                bool c1 = true, c2 = false;
                if (has_loaded_replay) {
                    if (replay_idx < loaded_replay.header.frame_count) {
                        p1 = loaded_replay.frames[replay_idx].p1;
                        p2 = loaded_replay.frames[replay_idx].p2;
                        controller_set_connected(&g_sb.input, 0, true);
                        controller_set_connected(&g_sb.input, 1, p2 != 0);
                        controller_set_buttons(&g_sb.input, 0, p1);
                        controller_set_buttons(&g_sb.input, 1, p2);
                        replay_idx++;
                    } else {
                        has_loaded_replay = false;
                        snprintf(status_msg, sizeof(status_msg), "Replay Finished");
                        title_dirty = true;
                    }
                } else if (event_count > 0) {
                    skyburner_input_apply_frame(&g_sb.input, events, event_count, g_sb.stats.frames_executed);
                    p1 = g_sb.input.seats[0].raw_buttons;
                    p2 = g_sb.input.seats[1].raw_buttons;
                } else if (!sdl_check) {
                    sdl3_input_sample_nes(&inp, &p1, &p2, &c1, &c2);
                    controller_set_connected(&g_sb.input, 0, c1);
                    controller_set_connected(&g_sb.input, 1, c2);
                    controller_set_buttons(&g_sb.input, 0, p1);
                    controller_set_buttons(&g_sb.input, 1, p2);
                }

                ok = machine_step_frame(250000u);
                if (!ok) break;

                if (rw.enabled && !has_loaded_replay && !recording_live) {
                    rewind_push_current(&rw, false);
                }
                if (recording_live) {
                    replay_record_frame(&live_rec, p1, p2, g_sb.stats.frames_executed,
                                        machine_state_digest(), machine_framebuffer_crc32());
                }

                float audio_buf[2048];
                size_t n_audio = machine_audio_drain(audio_buf, 2048u);
                if (audio_ok && n_audio > 0) {
                    sdl3_audio_push(&aud, audio_buf, n_audio);
                }
            }
        }

        if (sdl_check && menu_smoke) {
            if (!run_menu_smoke_step(&overlay, &vid, &menu, &hud_banner, rendered)) {
                ok = false;
                break;
            }
        }

        SkyburnerGameplayHud hud_now = cheats_read_hud_telemetry();
        if (menu.open || rewinding_now || prev_rewinding ||
            hud_now.stage_num != prev_hud_stage || hud_now.lives != prev_hud_lives ||
            ((rendered & 15u) == 0u && hud_now.in_gameplay)) {
            title_dirty = true;
        }
        prev_hud_stage = hud_now.stage_num;
        prev_hud_lives = hud_now.lives;
        prev_rewinding = rewinding_now;

        if (title_dirty) {
            update_window_title(&win, &menu, &rw, &vid, eff_extended_mode, paused,
                                audio_ok ? aud.muted : true,
                                skyburner_game_hooks_enabled(), cheats_any_active() || coop_is_enabled(),
                                recording_live, has_loaded_replay, rewinding_now, status_msg);
        }

        if (!sdl3_video_begin_frame(&vid, machine_framebuffer())) {
            ok = false;
            break;
        }
        if (menu.startup_prompt ||
            (!menu.locked_pure &&
             (menu.open || (eff_extended_mode && (hud_banner || (vid.ultrawide_wings && vid.game_x >= 100)))))) {
            Sdl3OverlaySnapshot snap;
            populate_overlay_snapshot(&snap, &win, &vid, &aud, audio_ok, &inp, &rw,
                                      eff_extended_mode, paused, hud_banner, persist_settings_enabled,
                                      recording_live, has_loaded_replay);
            sdl3_overlay_render(&overlay, &vid, &menu, &snap);
        }
        sdl3_video_end_frame(&vid);

        rendered++;
        if (max_frames > 0 && rendered >= max_frames) {
            break;
        }

        if (!sdl_check) {
            next_tick += frame_ns;
            uint64_t now = SDL_GetTicksNS();
            if (now < next_tick) {
                SDL_DelayNS(next_tick - now);
            } else if (now - next_tick > frame_ns * 4ULL) {
                next_tick = now;
            }
        }
    }

    if (recording_live) {
        replay_finalize(&live_rec, g_sb.stats.frames_executed,
                        machine_state_digest(), machine_framebuffer_crc32());
        replay_save_file(&live_rec, live_replay_out, err, sizeof(err));
        replay_free(&live_rec);
    }

    if (miss_log_path) {
        size_t miss_cnt = 0;
        machine_miss_log_write(miss_log_path, &miss_cnt);
    }

    if (sdl_check) {
        print_report(ok, eff_extended_mode, skyburner_game_hooks_enabled(), socd_filter, trace_enabled,
                     vid.aspect_mode, win.res_preset);
    }

    rewind_shutdown(&rw);
    sdl3_input_shutdown(&inp);
    sdl3_audio_destroy(&aud);
    sdl3_overlay_destroy(&overlay);
    sdl3_video_destroy(&vid);
    sdl3_window_destroy(&win);
    SDL_Quit();
    replay_free(&loaded_replay);
    machine_shutdown();
    return ok ? 0 : 1;
}
