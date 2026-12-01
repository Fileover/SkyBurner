#include "overlay.h"
#include "machine.h"
#include "ppu.h"

#include <stdio.h>
#include <string.h>

static void draw_filled_rect(SDL_Renderer *r, float x, float y, float w, float h,
                             uint8_t cr, uint8_t cg, uint8_t cb, uint8_t ca) {
    SDL_FRect rc = { x, y, w, h };
    SDL_SetRenderDrawColor(r, cr, cg, cb, ca);
    SDL_RenderFillRect(r, &rc);
}

static void draw_border_rect(SDL_Renderer *r, float x, float y, float w, float h,
                             uint8_t cr, uint8_t cg, uint8_t cb, uint8_t ca) {
    SDL_FRect rc = { x, y, w, h };
    SDL_SetRenderDrawColor(r, cr, cg, cb, ca);
    SDL_RenderRect(r, &rc);
}

static void draw_text(SDL_Renderer *r, float x, float y,
                      uint8_t cr, uint8_t cg, uint8_t cb, uint8_t ca,
                      const char *txt) {
    if (!txt || !txt[0]) return;
    SDL_SetRenderDrawColor(r, cr, cg, cb, ca);
    SDL_RenderDebugText(r, x, y, txt);
}

static const char *short_action_label(SkyburnerAction act) {
    switch (act) {
    case SB_ACT_UP:     return "Up";
    case SB_ACT_DOWN:   return "Down";
    case SB_ACT_LEFT:   return "Left";
    case SB_ACT_RIGHT:  return "Right";
    case SB_ACT_A:      return "A Vulcan";
    case SB_ACT_B:      return "B Missil";
    case SB_ACT_START:  return "Start";
    case SB_ACT_SELECT: return "Select";
    case SB_ACT_REWIND: return "Rewind";
    default:            return "Unknown";
    }
}

static void short_key_label(const char *kname, char *dst, size_t cap) {
    if (!kname || !kname[0]) {
        snprintf(dst, cap, "None");
        return;
    }
    if (strcmp(kname, "Right Shift") == 0) { snprintf(dst, cap, "RShift"); return; }
    if (strcmp(kname, "Left Shift") == 0)  { snprintf(dst, cap, "LShift"); return; }
    if (strcmp(kname, "Backspace") == 0)   { snprintf(dst, cap, "Bksp"); return; }
    if (strcmp(kname, "Return") == 0)      { snprintf(dst, cap, "Enter"); return; }
    snprintf(dst, cap, "%.7s", kname);
}

static const char *short_ps_label(SkyburnerPsButton btn) {
    switch (btn) {
    case PS_BTN_DPAD_UP:    return "D-Pad Up";
    case PS_BTN_DPAD_DOWN:  return "D-Pad Dn";
    case PS_BTN_DPAD_LEFT:  return "D-Pad Lt";
    case PS_BTN_DPAD_RIGHT: return "D-Pad Rt";
    default:                return input_config_ps_button_name(btn);
    }
}

void sdl3_overlay_init(Sdl3Overlay *ov, SDL_Renderer *renderer) {
    if (!ov) return;
    memset(ov, 0, sizeof(*ov));
    for (int s = 0; s < (int)SKYBURNER_SAVE_SLOT_COUNT; ++s) {
        snprintf(ov->slot_info[s].status_reason, sizeof(ov->slot_info[s].status_reason), "Empty");
        if (renderer) {
            ov->slot_thumbs[s] = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                                   SDL_TEXTUREACCESS_STREAMING,
                                                   (int)SKYBURNER_THUMB_WIDTH,
                                                   (int)SKYBURNER_THUMB_HEIGHT);
            if (ov->slot_thumbs[s]) {
                SDL_SetTextureScaleMode(ov->slot_thumbs[s], SDL_SCALEMODE_NEAREST);
            }
        }
    }
}

void sdl3_overlay_destroy(Sdl3Overlay *ov) {
    if (!ov) return;
    for (int s = 0; s < (int)SKYBURNER_SAVE_SLOT_COUNT; ++s) {
        if (ov->slot_thumbs[s]) {
            SDL_DestroyTexture(ov->slot_thumbs[s]);
            ov->slot_thumbs[s] = NULL;
        }
        ov->slot_has_thumb[s] = false;
    }
}

void sdl3_overlay_refresh_slot(Sdl3Overlay *ov, SDL_Renderer *renderer, int slot, const char *path) {
    (void)renderer;
    if (!ov || slot < 0 || slot >= (int)SKYBURNER_SAVE_SLOT_COUNT) return;
    uint32_t thumb[SKYBURNER_THUMB_WIDTH * SKYBURNER_THUMB_HEIGHT];
    if (savestate_inspect_file(path, &ov->slot_info[slot], thumb)) {
        if (ov->slot_thumbs[slot] &&
            SDL_UpdateTexture(ov->slot_thumbs[slot], NULL, thumb,
                              (int)(SKYBURNER_THUMB_WIDTH * sizeof(uint32_t)))) {
            ov->slot_has_thumb[slot] = true;
        } else {
            ov->slot_has_thumb[slot] = false;
        }
    } else {
        ov->slot_has_thumb[slot] = false;
    }
}

void sdl3_overlay_refresh_all_slots(Sdl3Overlay *ov, SDL_Renderer *renderer, const char *slot0_override) {
    if (!ov) return;
    for (int s = 0; s < (int)SKYBURNER_SAVE_SLOT_COUNT; ++s) {
        char path[256];
        menu_state_slot_path(s, slot0_override, path, sizeof(path));
        sdl3_overlay_refresh_slot(ov, renderer, s, path);
    }
}

static void render_mini_hud(SDL_Renderer *r, float ox, const Sdl3OverlaySnapshot *snap) {
    draw_filled_rect(r, ox + 4.0f, 4.0f, 248.0f, 12.0f, 8, 12, 24, 180);
    draw_border_rect(r, ox + 4.0f, 4.0f, 248.0f, 12.0f, 70, 140, 220, 200);

    char buf[44];
    const char *rw_tag = snap->rewind_enabled ? "RW" : "--";
    if (snap->hud.in_gameplay) {
        if (snap->coop_2jets) {
            snprintf(buf, sizeof(buf), "ENH STG:%02u L:%u P2M:%02u K:%u",
                     (unsigned)snap->hud.stage_num,
                     (unsigned)snap->hud.lives,
                     (unsigned)snap->coop_state.missiles,
                     (unsigned)snap->coop_state.kills);
        } else {
            snprintf(buf, sizeof(buf), "ENH STG:%02u L:%u M:%02u %s:%.1fs%s",
                     (unsigned)snap->hud.stage_num,
                     (unsigned)snap->hud.lives,
                     (unsigned)snap->hud.missiles,
                     rw_tag,
                     snap->rewind_seconds,
                     snap->cheats_hash ? " *" : "");
        }
    } else {
        snprintf(buf, sizeof(buf), "ENH F:%u %s %.4s %s:%.1fs%s",
                 snap->frames_executed,
                 snap->coop_2jets ? "2P" : "1P",
                 menu_state_aspect_label(snap->aspect_mode),
                 rw_tag,
                 snap->rewind_seconds,
                 snap->cheats_hash ? " *" : "");
    }
    draw_text(r, ox + 8.0f, 6.0f, 235, 245, 255, 255, buf);
}

static const char *p2_state_label(SkyburnerP2FlightState st) {
    switch (st) {
    case SB_P2_ALIVE:        return "FLYING";
    case SB_P2_DYING:        return "HIT!";
    case SB_P2_RESPAWN_WAIT: return "LAUNCH";
    case SB_P2_DOWN:         return "DOWN";
    case SB_P2_INACTIVE:
    default:                 return "STANDBY";
    }
}

static void render_ultrawide_wings(SDL_Renderer *r, const Sdl3Video *vid, const Sdl3OverlaySnapshot *snap) {
    if (!snap->extended_mode || !snap->ultrawide_wings || vid->game_x < 100) return;

    float lx = 6.0f;
    float lw = (float)vid->game_x - 12.0f;
    float rx = (float)(vid->game_x + vid->game_w) + 6.0f;
    float rw = (float)(vid->logical_w - (vid->game_x + vid->game_w)) - 12.0f;

    /* Left Tactical Wing Panel */
    draw_filled_rect(r, lx, 8.0f, lw, 224.0f, 8, 14, 28, 200);
    draw_border_rect(r, lx, 8.0f, lw, 224.0f, 55, 115, 185, 210);
    draw_filled_rect(r, lx + 1.0f, 9.0f, lw - 2.0f, 13.0f, 20, 42, 78, 235);
    draw_text(r, lx + 5.0f, 11.0f, 135, 220, 255, 255, "ENH TACTICAL");

    char line[32];
    if (snap->hud.in_gameplay) {
        snprintf(line, sizeof(line), "STG %02u  P1 L:%u",
                 (unsigned)snap->hud.stage_num, (unsigned)snap->hud.lives);
        draw_text(r, lx + 5.0f, 28.0f, 225, 240, 255, 255, line);
        snprintf(line, sizeof(line), "MSL:%02u  KILLS:%02u",
                 (unsigned)snap->hud.missiles, (unsigned)snap->hud.stage_kills);
        draw_text(r, lx + 5.0f, 40.0f, 185, 215, 245, 255, line);
        snprintf(line, sizeof(line), "SCR:%08u", snap->hud.score);
        draw_text(r, lx + 5.0f, 52.0f, 255, 220, 110, 255, line);
    } else {
        draw_text(r, lx + 5.0f, 28.0f, 190, 210, 235, 255,
                  snap->hud.in_demo ? "ATTRACT DEMO" : "MISSION STANDBY");
        snprintf(line, sizeof(line), "FRAME:%u", snap->frames_executed);
        draw_text(r, lx + 5.0f, 40.0f, 165, 190, 220, 255, line);
        snprintf(line, sizeof(line), "REWIND:%.1fs", snap->rewind_seconds);
        draw_text(r, lx + 5.0f, 52.0f, 165, 215, 245, 255, line);
    }

    /* Live Tactical Radar Box */
    float rad_w = lw - 12.0f;
    if (rad_w > 92.0f) rad_w = 92.0f;
    float rad_h = 78.0f;
    float rad_x = lx + (lw - rad_w) * 0.5f;
    float rad_y = 72.0f;
    draw_filled_rect(r, rad_x, rad_y, rad_w, rad_h, 4, 10, 20, 220);
    draw_border_rect(r, rad_x, rad_y, rad_w, rad_h, 45, 125, 140, 220);
    draw_text(r, rad_x + 4.0f, rad_y + 3.0f, 95, 205, 195, 255, "RADAR");

    if (snap->hud.in_gameplay) {
        int p1x = (int)g_sb.ram[AB_RAM_PLAYER_Y];
        int p1y = (int)g_sb.ram[AB_RAM_PLAYER_X];
        float px = rad_x + ((float)p1x / 255.0f) * (rad_w - 6.0f) + 2.0f;
        float py = rad_y + 12.0f + ((float)p1y / 240.0f) * (rad_h - 16.0f);
        draw_filled_rect(r, px - 1.5f, py - 1.5f, 4.0f, 4.0f, 255, 255, 255, 255);

        if (snap->coop_2jets && snap->coop_state.state == SB_P2_ALIVE) {
            float qx = rad_x + ((float)snap->coop_state.x / 255.0f) * (rad_w - 6.0f) + 2.0f;
            float qy = rad_y + 12.0f + ((float)snap->coop_state.y / 240.0f) * (rad_h - 16.0f);
            draw_filled_rect(r, qx - 1.5f, qy - 1.5f, 4.0f, 4.0f, 100, 225, 255, 255);
        }

        for (unsigned s = 0; s < 6u; ++s) {
            uint16_t base = (uint16_t)(0x0400u + s * 0x20u);
            uint8_t flags = g_sb.ram[base];
            if ((flags & 0x80u) == 0u || (flags & 0x1Cu) != 0u) continue;
            if (g_sb.ram[base + 0x1Bu] != 0u || g_sb.ram[base + 0x1Du] != 0u) continue;
            int ex = (int)g_sb.ram[base + 0x1Cu];
            int ey = (int)g_sb.ram[base + 0x1Au];
            float rxp = rad_x + ((float)ex / 255.0f) * (rad_w - 6.0f) + 2.0f;
            float ryp = rad_y + 12.0f + ((float)ey / 240.0f) * (rad_h - 16.0f);
            draw_filled_rect(r, rxp - 1.0f, ryp - 1.0f, 3.0f, 3.0f, 255, 165, 55, 255);
        }
    }

    snprintf(line, sizeof(line), "%s / %s",
             menu_state_aspect_label(snap->aspect_mode),
             menu_state_resolution_label(snap->resolution_preset));
    draw_text(r, lx + 5.0f, 164.0f, 160, 210, 255, 255, line);
    snprintf(line, sizeof(line), "SL:%s  PADS:%d",
             menu_state_scanline_label(snap->scanlines), snap->connected_gamepads);
    draw_text(r, lx + 5.0f, 178.0f, 150, 185, 215, 255, line);
    draw_text(r, lx + 5.0f, 214.0f, 130, 175, 210, 255, "[F1/L1+R1] Menu");

    /* Right Wingman / Extended Status Panel */
    draw_filled_rect(r, rx, 8.0f, rw, 224.0f, 8, 14, 28, 200);
    draw_border_rect(r, rx, 8.0f, rw, 224.0f, 55, 115, 185, 210);
    draw_filled_rect(r, rx + 1.0f, 9.0f, rw - 2.0f, 13.0f, 20, 42, 78, 235);

    if (snap->coop_2jets) {
        draw_text(r, rx + 5.0f, 11.0f, 115, 235, 255, 255, "P2 WINGMAN");
        snprintf(line, sizeof(line), "STATUS:%s", p2_state_label(snap->coop_state.state));
        draw_text(r, rx + 5.0f, 28.0f, 130, 235, 255, 255, line);
        snprintf(line, sizeof(line), "LIVES:%u (%s)",
                 (unsigned)(snap->coop_lives_policy == SB_COOP_LIVES_SHARED
                            ? snap->hud.lives : snap->coop_state.lives),
                 snap->coop_lives_policy == SB_COOP_LIVES_SHARED ? "SHR" : "IND");
        draw_text(r, rx + 5.0f, 42.0f, 200, 230, 255, 255, line);
        snprintf(line, sizeof(line), "MSL:%02u KILLS:%u",
                 (unsigned)snap->coop_state.missiles, (unsigned)snap->coop_state.kills);
        draw_text(r, rx + 5.0f, 56.0f, 200, 230, 255, 255, line);
        snprintf(line, sizeof(line), "P2 SCR:%u", snap->coop_state.score);
        draw_text(r, rx + 5.0f, 70.0f, 255, 220, 110, 255, line);
        draw_text(r, rx + 5.0f, 92.0f,
                  snap->coop_state.locked_enemy_slot >= 0 ? 255 : 130,
                  snap->coop_state.locked_enemy_slot >= 0 ? 185 : 175,
                  snap->coop_state.locked_enemy_slot >= 0 ? 60 : 205,
                  255,
                  snap->coop_state.locked_enemy_slot >= 0 ? "TARGET: LOCK ON!" : "TARGET: SCAN");
        draw_text(r, rx + 5.0f, 128.0f, 155, 195, 235, 255, "P2 PLAYSTATION:");
        draw_text(r, rx + 5.0f, 140.0f, 185, 215, 240, 255, "D-Pad / L-Stick");
        draw_text(r, rx + 5.0f, 152.0f, 185, 215, 240, 255, "O/R1:Gun X/Sq:Msl");
        draw_text(r, rx + 5.0f, 170.0f, 155, 195, 235, 255, "P2 KEYBOARD:");
        draw_text(r, rx + 5.0f, 182.0f, 185, 215, 240, 255, "Num4865/TFGH");
        draw_text(r, rx + 5.0f, 194.0f, 185, 215, 240, 255, "Num1/R  Num2/Y");
    } else {
        draw_text(r, rx + 5.0f, 11.0f, 135, 220, 255, 255, "SKYBURNER ENH");
        draw_text(r, rx + 5.0f, 28.0f, 200, 225, 250, 255, "1-JET SORTIE");
        draw_text(r, rx + 5.0f, 44.0f, 155, 195, 230, 255, "Enable 2-Jet Co-op");
        draw_text(r, rx + 5.0f, 56.0f, 155, 195, 230, 255, "in MODS menu!");
        snprintf(line, sizeof(line), "CHEATS:%s", snap->cheats_hash ? "ACTIVE" : "NONE");
        draw_text(r, rx + 5.0f, 84.0f, 255, 215, 120, 255, line);
        snprintf(line, sizeof(line), "HASH:%08X", snap->cheats_hash);
        draw_text(r, rx + 5.0f, 96.0f, 165, 190, 220, 255, line);
        draw_text(r, rx + 5.0f, 134.0f, 155, 195, 235, 255, "PLAYSTATION PAD:");
        draw_text(r, rx + 5.0f, 146.0f, 185, 215, 240, 255, "O/R1 : Vulcan");
        draw_text(r, rx + 5.0f, 158.0f, 185, 215, 240, 255, "X/Sq : Missiles");
        draw_text(r, rx + 5.0f, 170.0f, 185, 215, 240, 255, "L2   : Rewind");
        draw_text(r, rx + 5.0f, 182.0f, 185, 215, 240, 255, "L1+R1: Menu");
    }
    draw_text(r, rx + 5.0f, 214.0f, 130, 175, 210, 255, "Core: 256x240px");
}

static void render_tab_game(const Sdl3Overlay *ov, SDL_Renderer *r, float ox,
                            const SkyburnerMenuState *menu, const Sdl3OverlaySnapshot *snap) {
    const int cur = menu->cursor[SB_MENU_TAB_GAME];
    const int slot = menu->selected_slot;
    char labels[9][28];

    snprintf(labels[0], sizeof(labels[0]), "Resume Game");
    snprintf(labels[1], sizeof(labels[1]), "Mode: <%8s>", menu_state_mode_label(snap->extended_mode));
    snprintf(labels[2], sizeof(labels[2]), "Reset Machine");
    snprintf(labels[3], sizeof(labels[3]), "Slot: < Slot %d >", slot);
    snprintf(labels[4], sizeof(labels[4]), "Save to Slot %d", slot);
    snprintf(labels[5], sizeof(labels[5]), "Load Slot %d", slot);
    snprintf(labels[6], sizeof(labels[6]), "Pause: %s", snap->paused ? "ON" : "OFF");
    snprintf(labels[7], sizeof(labels[7]), "Rec Replay: %s", snap->recording_replay ? "REC" : "OFF");
    snprintf(labels[8], sizeof(labels[8]), "Quit SkyBurner");

    for (int i = 0; i < 9; ++i) {
        float ry = 40.0f + (float)i * 11.0f;
        bool sel = (i == cur);
        if (sel) {
            draw_filled_rect(r, ox + 8.0f, ry - 1.0f, 162.0f, 10.0f, 40, 82, 145, 235);
        }
        char line[48];
        snprintf(line, sizeof(line), "%c %.25s", sel ? '>' : ' ', labels[i]);
        draw_text(r, ox + 10.0f, ry + 1.0f,
                  sel ? 255 : 215, sel ? 255 : 225, sel ? 255 : 240, 255, line);
    }

    /* Right-side slot preview & live 64x60 thumbnail card */
    draw_filled_rect(r, ox + 174.0f, 40.0f, 68.0f, 98.0f, 10, 16, 30, 240);
    draw_border_rect(r, ox + 174.0f, 40.0f, 68.0f, 98.0f, 65, 115, 185, 255);

    const SkyburnerSaveSlotInfo *info = &ov->slot_info[slot];
    SDL_FRect thumb_dst = { ox + 176.0f, 42.0f, 64.0f, 60.0f };
    if (ov->slot_has_thumb[slot] && ov->slot_thumbs[slot]) {
        SDL_RenderTexture(r, ov->slot_thumbs[slot], NULL, &thumb_dst);
    } else {
        draw_filled_rect(r, thumb_dst.x, thumb_dst.y, thumb_dst.w, thumb_dst.h, 18, 24, 40, 255);
        draw_text(r, ox + 188.0f, 68.0f, 140, 155, 180, 255, info->exists ? "BAD" : "EMPTY");
    }

    if (info->valid_format) {
        char fbuf[16];
        snprintf(fbuf, sizeof(fbuf), "F:%05u", info->frames_executed);
        draw_text(r, ox + 177.0f, 105.0f, 200, 220, 245, 255, fbuf);
        if (info->has_ab_hud) {
            char hbuf[16];
            snprintf(hbuf, sizeof(hbuf), "S:%02u L:%u",
                     (unsigned)info->ab_stage, (unsigned)info->ab_lives);
            draw_text(r, ox + 177.0f, 115.0f, 165, 225, 255, 255, hbuf);
        } else {
            draw_text(r, ox + 177.0f, 115.0f, 165, 185, 210, 255, "TITLE");
        }
        draw_text(r, ox + 177.0f, 125.0f,
                  info->compatible ? 110 : 255,
                  info->compatible ? 235 : 190,
                  info->compatible ? 130 : 80,
                  255,
                  info->compatible ? "READY" : "MISMATCH");
    } else {
        draw_text(r, ox + 177.0f, 110.0f,
                  info->exists ? 245 : 150,
                  info->exists ? 105 : 160,
                  info->exists ? 105 : 175,
                  255,
                  info->exists ? "CORRUPT" : "NO DATA");
    }

    draw_filled_rect(r, ox + 8.0f, 144.0f, 236.0f, 64.0f, 10, 15, 28, 220);
    draw_border_rect(r, ox + 8.0f, 144.0f, 236.0f, 64.0f, 45, 75, 120, 255);

    char mode_line[40];
    snprintf(mode_line, sizeof(mode_line), "Profile: %s  RW:%.1fs(%zu)",
             snap->extended_mode ? "ENHANCED" : "PURE (STOCK)",
             snap->rewind_seconds, snap->rewind_slots);
    draw_text(r, ox + 12.0f, 150.0f, 175, 205, 240, 255, mode_line);

    char slot_line[40];
    snprintf(slot_line, sizeof(slot_line), "Slot %d: %.19s", slot, info->status_reason);
    draw_text(r, ox + 12.0f, 164.0f, 195, 210, 225, 255, slot_line);

    if (menu->status_banner[0]) {
        char st_line[30];
        snprintf(st_line, sizeof(st_line), "%.28s", menu->status_banner);
        draw_text(r, ox + 12.0f, 184.0f, 255, 215, 100, 255, st_line);
    }

    draw_text(r, ox + 10.0f, 219.0f, 150, 180, 215, 255, "D-Pad:Nav X:OK O:Back L1/R1");
}

static void render_tab_mods(SDL_Renderer *r, float ox,
                            const SkyburnerMenuState *menu, const Sdl3OverlaySnapshot *snap) {
    const int cur = menu->cursor[SB_MENU_TAB_MODS];
    const SkyburnerCheatConfig *cc = snap->cheat_cfg;
    char stg_str[12];
    if (cc && cc->start_stage > 0) {
        snprintf(stg_str, sizeof(stg_str), "Stg %02u", (unsigned)cc->start_stage);
    } else {
        snprintf(stg_str, sizeof(stg_str), "Stock");
    }

    char rows[9][34];
    snprintf(rows[0], sizeof(rows[0]), "[ENH] 2-Jet Co-op    [%3s]", snap->coop_2jets ? "ON" : "OFF");
    snprintf(rows[1], sizeof(rows[1]), "[ENH] Co-op Lives  <%6s>",
             snap->coop_lives_policy == SB_COOP_LIVES_INDEPENDENT ? "Indep" : "Shared");
    snprintf(rows[2], sizeof(rows[2]), "[ENH] Invuln         [%3s]", (cc && cc->invulnerable) ? "ON" : "OFF");
    snprintf(rows[3], sizeof(rows[3]), "[ENH] Inf Lives      [%3s]", (cc && cc->infinite_lives) ? "ON" : "OFF");
    snprintf(rows[4], sizeof(rows[4]), "[ENH] Inf Missiles   [%3s]", (cc && cc->infinite_missiles) ? "ON" : "OFF");
    snprintf(rows[5], sizeof(rows[5]), "[ENH] Start   <%10s>", stg_str);
    snprintf(rows[6], sizeof(rows[6]), "Telemetry Hooks      [%3s]", snap->hooks_enabled ? "ON" : "OFF");
    snprintf(rows[7], sizeof(rows[7]), "[ENH] Apply Stage & Reset");
    snprintf(rows[8], sizeof(rows[8]), "Disable All Mods & Co-op");

    for (int i = 0; i < 9; ++i) {
        float ry = 40.0f + (float)i * 11.0f;
        bool sel = (i == cur);
        if (sel) {
            draw_filled_rect(r, ox + 8.0f, ry - 1.0f, 236.0f, 10.0f, 40, 82, 145, 235);
        }
        char line[48];
        snprintf(line, sizeof(line), "%c %.30s", sel ? '>' : ' ', rows[i]);
        uint8_t cr = sel ? 255 : ((snap->extended_mode || i == 6 || i == 8) ? 215 : 135);
        uint8_t cg = sel ? 255 : ((snap->extended_mode || i == 6 || i == 8) ? 225 : 145);
        uint8_t cb = sel ? 255 : ((snap->extended_mode || i == 6 || i == 8) ? 240 : 165);
        draw_text(r, ox + 10.0f, ry + 1.0f, cr, cg, cb, 255, line);
    }

    draw_filled_rect(r, ox + 8.0f, 144.0f, 236.0f, 64.0f, 10, 15, 28, 220);
    draw_border_rect(r, ox + 8.0f, 144.0f, 236.0f, 64.0f, 45, 75, 120, 255);

    char l1[36], l2[36], l3[36];
    if (snap->hud.in_gameplay) {
        snprintf(l1, sizeof(l1), "HUD:STG %02u L:%u M:%02u %s",
                 (unsigned)snap->hud.stage_num, (unsigned)snap->hud.lives,
                 (unsigned)snap->hud.missiles, snap->coop_2jets ? "2P" : "1P");
        snprintf(l2, sizeof(l2), "SCORE:%08u P2K:%u",
                 snap->hud.score, (unsigned)snap->coop_state.kills);
    } else {
        snprintf(l1, sizeof(l1), "HUD: %s [%s]",
                 snap->hud.in_demo ? "ATTRACT DEMO" : "TITLE / BOOT",
                 snap->extended_mode ? "ENH" : "PURE");
        snprintf(l2, sizeof(l2), "Stage $C0 -> $DD12 on Start");
    }
    snprintf(l3, sizeof(l3), "MODE HASH: 0x%08X", snap->cheats_hash);
    draw_text(r, ox + 12.0f, 150.0f, 165, 225, 255, 255, l1);
    draw_text(r, ox + 12.0f, 162.0f, 195, 210, 230, 255, l2);
    draw_text(r, ox + 12.0f, 174.0f, 170, 190, 215, 255, l3);

    if (menu->status_banner[0]) {
        char st_line[30];
        snprintf(st_line, sizeof(st_line), "%.28s", menu->status_banner);
        draw_text(r, ox + 12.0f, 190.0f, 255, 215, 100, 255, st_line);
    }

    draw_text(r, ox + 10.0f, 219.0f, 150, 180, 215, 255, "X/L/R:Toggle O:Close L1/R1");
}

static void render_tab_controls(SDL_Renderer *r, float ox,
                                const SkyburnerMenuState *menu, const Sdl3OverlaySnapshot *snap) {
    const int cur = menu->cursor[SB_MENU_TAB_CONTROLS];
    const SkyburnerInputConfig *cfg = snap->input_cfg;
    const SkyburnerPlayerProfile *p1 = cfg ? &cfg->players[0] : NULL;

    draw_text(r, ox + 10.0f, 40.0f, 130, 200, 255, 255, "  ACTION   KEY     PS PAD");

    for (int i = 0; i < 13; ++i) {
        float ry = 50.0f + (float)i * 10.0f;
        bool sel = (i == cur);
        bool capturing = (menu->capturing_bind && (int)menu->capture_action == i);
        if (capturing) {
            draw_filled_rect(r, ox + 8.0f, ry - 1.0f, 236.0f, 10.0f, 165, 105, 18, 240);
        } else if (sel) {
            draw_filled_rect(r, ox + 8.0f, ry - 1.0f, 236.0f, 10.0f, 40, 82, 145, 235);
        }

        char line[34];
        if (i < SB_ACT_COUNT) {
            if (capturing) {
                snprintf(line, sizeof(line), "> %-8s <PRESS KEY / PS>",
                         short_action_label((SkyburnerAction)i));
            } else {
                char kb[12];
                short_key_label(p1 ? p1->key_primary[i] : "", kb, sizeof(kb));
                const char *psb = p1 ? short_ps_label(p1->pad_primary[i]) : "None";
                snprintf(line, sizeof(line), "%c %-8s %-7s %.8s",
                         sel ? '>' : ' ',
                         short_action_label((SkyburnerAction)i),
                         kb, psb);
            }
        } else if (i == 9) {
            const char *pname = (cfg && strcmp(cfg->profile_name, "arcade_triggers") == 0)
                ? "Arcade Trig" : "Default";
            snprintf(line, sizeof(line), "%c Preset     <%-11s>", sel ? '>' : ' ', pname);
        } else if (i == 10) {
            double dz = p1 ? (double)p1->analog_deadzone : 0.30;
            snprintf(line, sizeof(line), "%c Deadzone   < %.2f >", sel ? '>' : ' ', dz);
        } else if (i == 11) {
            snprintf(line, sizeof(line), "%c SOCD Neut  [%3s]",
                     sel ? '>' : ' ', (cfg && cfg->socd_neutral) ? "ON" : "OFF");
        } else {
            snprintf(line, sizeof(line), "%c Reset Defaults & Save", sel ? '>' : ' ');
        }
        draw_text(r, ox + 10.0f, ry + 1.0f,
                  sel ? 255 : 215, sel ? 255 : 225, sel ? 255 : 240, 255, line);
    }

    char info_line[38];
    snprintf(info_line, sizeof(info_line), "Pads:%d  P2:%s  Cfg:auto-saved",
             snap->connected_gamepads, snap->coop_2jets ? "2-Jet" : "Stock");
    draw_text(r, ox + 10.0f, 186.0f, 165, 200, 235, 255, info_line);

    if (menu->status_banner[0]) {
        char st_line[30];
        snprintf(st_line, sizeof(st_line), "%.28s", menu->status_banner);
        draw_text(r, ox + 10.0f, 198.0f, 255, 215, 100, 255, st_line);
    }

    draw_text(r, ox + 10.0f, 219.0f, 150, 180, 215, 255, "X:Bind L/R:Adj Esc:Cancel");
}

static void render_tab_display(SDL_Renderer *r, float ox, const Sdl3Video *vid,
                               const SkyburnerMenuState *menu, const Sdl3OverlaySnapshot *snap) {
    const int cur = menu->cursor[SB_MENU_TAB_DISPLAY];
    char rows[11][34];

    snprintf(rows[0], sizeof(rows[0]), "Integer Scale        [%3s]", snap->integer_scale ? "ON" : "OFF");
    snprintf(rows[1], sizeof(rows[1]), "[ENH] Aspect     <%7s>", menu_state_aspect_label(snap->aspect_mode));
    snprintf(rows[2], sizeof(rows[2]), "[ENH] Res     <%10s>", menu_state_resolution_label(snap->resolution_preset));
    snprintf(rows[3], sizeof(rows[3]), "[ENH] 21:9 StaticCam [%3s]", snap->wide_static_camera ? "ON" : "OFF");
    snprintf(rows[4], sizeof(rows[4]), "[ENH] Wide Wings     [%3s]", snap->ultrawide_wings ? "ON" : "OFF");
    snprintf(rows[5], sizeof(rows[5]), "[ENH] Scanlines  <%7s>", menu_state_scanline_label(snap->scanlines));
    snprintf(rows[6], sizeof(rows[6]), "Fullscreen           [%3s]", snap->fullscreen ? "ON" : "OFF");
    snprintf(rows[7], sizeof(rows[7]), "Audio Mute           [%3s]", snap->muted ? "ON" : "OFF");
    snprintf(rows[8], sizeof(rows[8]), "[ENH] Mini HUD       [%3s]", snap->hud_banner ? "ON" : "OFF");
    snprintf(rows[9], sizeof(rows[9]), "Clear Rewind Buffer");
    snprintf(rows[10], sizeof(rows[10]), "Reset Display Defaults");

    for (int i = 0; i < 11; ++i) {
        float ry = 39.0f + (float)i * 9.6f;
        bool sel = (i == cur);
        if (sel) {
            draw_filled_rect(r, ox + 8.0f, ry - 1.0f, 236.0f, 9.5f, 40, 82, 145, 235);
        }
        char line[48];
        snprintf(line, sizeof(line), "%c %.30s", sel ? '>' : ' ', rows[i]);
        bool stock_row = (i == 0 || i == 6 || i == 7 || i == 9 || i == 10);
        uint8_t cr = sel ? 255 : ((snap->extended_mode || stock_row) ? 215 : 135);
        uint8_t cg = sel ? 255 : ((snap->extended_mode || stock_row) ? 225 : 145);
        uint8_t cb = sel ? 255 : ((snap->extended_mode || stock_row) ? 240 : 165);
        draw_text(r, ox + 10.0f, ry + 0.5f, cr, cg, cb, 255, line);
    }

    draw_filled_rect(r, ox + 8.0f, 148.0f, 236.0f, 60.0f, 10, 15, 28, 220);
    draw_border_rect(r, ox + 8.0f, 148.0f, 236.0f, 60.0f, 45, 75, 120, 255);

    char res_line[36];
    snprintf(res_line, sizeof(res_line), "Canvas:%dx%d  Cfg:%s",
             vid->logical_w, vid->logical_h,
             snap->settings_persistent ? "auto-save" : "session");
    draw_text(r, ox + 12.0f, 154.0f, 165, 225, 255, 255, res_line);
    bool full_21_9 = (snap->extended_mode && snap->wide_static_camera && snap->aspect_mode == SB_ASPECT_21_9);
    draw_text(r, ox + 12.0f, 166.0f, 180, 200, 220, 255,
              full_21_9 ? "21:9 Full Playfield (560x240)" : "Core PPU: 256x240 exact");

    if (menu->status_banner[0]) {
        char st_line[30];
        snprintf(st_line, sizeof(st_line), "%.28s", menu->status_banner);
        draw_text(r, ox + 12.0f, 186.0f, 255, 215, 100, 255, st_line);
    }

    draw_text(r, ox + 10.0f, 219.0f, 150, 180, 215, 255, "X/L/R:Change O:Close L1/R1");
}

static void render_startup_mode_prompt(SDL_Renderer *r, const Sdl3Video *vid,
                                       const SkyburnerMenuState *menu) {
    const float ox = (float)(vid->logical_w - NES_PPU_WIDTH) * 0.5f;

    draw_filled_rect(r, 0.0f, 0.0f, (float)vid->logical_w, (float)vid->logical_h, 4, 8, 18, 220);

    draw_filled_rect(r, ox + 8.0f, 18.0f, 240.0f, 204.0f, 12, 18, 34, 244);
    draw_border_rect(r, ox + 8.0f, 18.0f, 240.0f, 204.0f, 80, 165, 255, 255);

    draw_filled_rect(r, ox + 9.0f, 19.0f, 238.0f, 15.0f, 26, 50, 92, 255);
    draw_text(r, ox + 28.0f, 22.0f, 245, 250, 255, 255, "SKYBURNER - SELECT MODE");

    draw_text(r, ox + 18.0f, 40.0f, 175, 210, 245, 255, "Choose gameplay mode:");

    /* Card 0: PURE (ORIGINAL) */
    bool pure_sel = (menu->startup_cursor == 0);
    draw_filled_rect(r, ox + 16.0f, 52.0f, 224.0f, 62.0f,
                     pure_sel ? 36 : 16, pure_sel ? 78 : 24, pure_sel ? 138 : 44, 245);
    draw_border_rect(r, ox + 16.0f, 52.0f, 224.0f, 62.0f,
                     pure_sel ? 130 : 55, pure_sel ? 210 : 85, pure_sel ? 255 : 130, 255);
    draw_text(r, ox + 24.0f, 58.0f,
              pure_sel ? 255 : 190, pure_sel ? 255 : 205, pure_sel ? 255 : 225, 255,
              pure_sel ? "> PURE (ORIGINAL)" : "  PURE (ORIGINAL)");
    draw_text(r, ox + 28.0f, 72.0f, 200, 225, 250, 255, "Stock Famicom 256x240 exact");
    draw_text(r, ox + 28.0f, 84.0f, 185, 210, 235, 255, "All options OFF, no menus");
    draw_text(r, ox + 28.0f, 96.0f, 165, 195, 225, 255, "Plays like original hardware");

    /* Card 1: ENHANCED */
    bool enh_sel = (menu->startup_cursor == 1);
    draw_filled_rect(r, ox + 16.0f, 122.0f, 224.0f, 62.0f,
                     enh_sel ? 36 : 16, enh_sel ? 78 : 24, enh_sel ? 138 : 44, 245);
    draw_border_rect(r, ox + 16.0f, 122.0f, 224.0f, 62.0f,
                     enh_sel ? 130 : 55, enh_sel ? 210 : 85, enh_sel ? 255 : 130, 255);
    draw_text(r, ox + 24.0f, 128.0f,
              enh_sel ? 255 : 190, enh_sel ? 255 : 205, enh_sel ? 255 : 225, 255,
              enh_sel ? "> ENHANCED" : "  ENHANCED");
    draw_text(r, ox + 28.0f, 142.0f, 200, 225, 250, 255, "21:9 Static Cam (560x240)");
    draw_text(r, ox + 28.0f, 154.0f, 185, 210, 235, 255, "Cheats, Rewind & Save Slots");
    draw_text(r, ox + 28.0f, 166.0f, 165, 195, 225, 255, "Overlay menu via F1 / L1+R1");

    SDL_SetRenderDrawColor(r, 70, 130, 205, 220);
    SDL_RenderLine(r, ox + 12.0f, 196.0f, ox + 244.0f, 196.0f);
    draw_text(r, ox + 18.0f, 204.0f, 155, 195, 235, 255, "D-Pad/Arrows:Pick  X/Enter:Go");
}

void sdl3_overlay_render(const Sdl3Overlay *ov, const Sdl3Video *vid,
                         const SkyburnerMenuState *menu, const Sdl3OverlaySnapshot *snap) {
    if (!ov || !vid || !vid->renderer || !menu || !snap) return;

    SDL_Renderer *r = vid->renderer;
    if (menu->startup_prompt) {
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
        render_startup_mode_prompt(r, vid, menu);
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
        SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
        return;
    }

    if (menu->locked_pure) {
        return;
    }

    bool draw_wings = (!menu->open && snap->extended_mode && snap->ultrawide_wings && vid->game_x >= 100);
    bool draw_hud = (!menu->open && snap->extended_mode && snap->hud_banner);
    if (!menu->open && !draw_hud && !draw_wings) return;

    const float ox = (float)(vid->logical_w - NES_PPU_WIDTH) * 0.5f;

    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);

    if (!menu->open) {
        if (draw_wings) {
            render_ultrawide_wings(r, vid, snap);
        }
        if (draw_hud) {
            render_mini_hud(r, ox, snap);
        }
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
        SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
        return;
    }

    /* Full-screen translucent dim backdrop */
    draw_filled_rect(r, 0.0f, 0.0f, (float)vid->logical_w, (float)vid->logical_h, 4, 8, 18, 185);

    /* Main overlay panel (248x228 centered inside canvas) */
    draw_filled_rect(r, ox + 4.0f, 6.0f, 248.0f, 228.0f, 14, 20, 36, 238);
    draw_border_rect(r, ox + 4.0f, 6.0f, 248.0f, 228.0f, 80, 165, 255, 255);

    /* Header bar with explicit [PURE] / [ENHANCED] mode badge */
    draw_filled_rect(r, ox + 5.0f, 7.0f, 246.0f, 14.0f, 26, 46, 84, 255);
    draw_text(r, ox + 10.0f, 10.0f, 245, 250, 255, 255,
              snap->extended_mode ? "SKYBURNER [ENHANCED]" : "SKYBURNER [PURE]");
    draw_text(r, ox + 188.0f, 10.0f, 130, 220, 255, 255, "[F1/L1+R1]");

    /* 4 evenly spaced tab pills */
    for (int t = 0; t < SB_MENU_TAB_COUNT; ++t) {
        float tx = ox + 8.0f + (float)t * 60.0f;
        bool active = ((int)menu->tab == t);
        if (active) {
            draw_filled_rect(r, tx, 23.0f, 58.0f, 12.0f, 44, 96, 170, 255);
            draw_border_rect(r, tx, 23.0f, 58.0f, 12.0f, 120, 195, 255, 255);
        } else {
            draw_filled_rect(r, tx, 23.0f, 58.0f, 12.0f, 20, 30, 52, 255);
            draw_border_rect(r, tx, 23.0f, 58.0f, 12.0f, 45, 70, 110, 255);
        }
        draw_text(r, tx + 13.0f, 25.0f,
                  active ? 255 : 165, active ? 255 : 180, active ? 255 : 205, 255,
                  menu_state_tab_label((SkyburnerMenuTab)t));
    }

    /* Dividers above content and above footer */
    SDL_SetRenderDrawColor(r, 70, 130, 205, 220);
    SDL_RenderLine(r, ox + 6.0f, 37.0f, ox + 249.0f, 37.0f);
    SDL_RenderLine(r, ox + 6.0f, 214.0f, ox + 249.0f, 214.0f);

    switch (menu->tab) {
    case SB_MENU_TAB_GAME:     render_tab_game(ov, r, ox, menu, snap); break;
    case SB_MENU_TAB_MODS:     render_tab_mods(r, ox, menu, snap); break;
    case SB_MENU_TAB_CONTROLS: render_tab_controls(r, ox, menu, snap); break;
    case SB_MENU_TAB_DISPLAY:  render_tab_display(r, ox, vid, menu, snap); break;
    default: break;
    }

    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
}
