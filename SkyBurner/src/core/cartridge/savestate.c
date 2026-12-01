#include "savestate.h"
#include "cheats.h"
#include "coop.h"
#include "cpu6502.h"
#include "cyc_hooks.h"
#include "cyc_recomp.h"
#include "cyc_trace.h"
#include "game.h"
#include "hw.h"
#include "machine.h"
#include "wide_playfield.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char magic[4];
    uint32_t version;
    uint32_t payload_size;
    uint32_t payload_crc32;
    char rom_sha256[65];
    uint8_t socd_neutral;
    uint8_t hooks_enabled;
    uint8_t reserved;
    uint32_t rom_prg_crc32;
    uint32_t rom_chr_crc32;
    uint32_t recomp_prg_hash;
    uint32_t recomp_cart_hash;
    uint32_t cheats_hash;
} SkyburnerSaveHeader;

typedef struct {
    Cpu6502 cpu;
    uint8_t ram[2048];
    uint8_t wram[8192];
    uint8_t cpu_data_bus;
    Sunsoft4State mapper;
    NesPpu ppu;
    NesApu apu;
    ControllerSystem input;
    SkyburnerExecStats stats;
    uint8_t hw_frame_done;
    uint8_t hw_observe_hit;
    uint8_t hw_frame_end_hit;
    uint8_t cyc_hook_hit;
    int32_t hw_observe_line;
    int32_t hw_dma_stalls;
    int32_t cyc_hook_passed;
    uint8_t cyc_trace_enabled;
    uint32_t cyc_trace_cycle;
    uint64_t cyc_trace_hash;
    SkyburnerCoopState coop;
    SkyburnerWidePlayfieldState wide;
} SkyburnerSavePayload;

static void set_err(char *err_buf, size_t err_cap, const char *msg) {
    if (err_buf && err_cap > 0) snprintf(err_buf, err_cap, "%s", msg);
}

size_t savestate_serialized_size(void) {
    return sizeof(SkyburnerSaveHeader) + sizeof(SkyburnerSavePayload);
}

bool savestate_save_buffer(uint8_t *dst, size_t dst_cap, size_t *out_written) {
    size_t total = savestate_serialized_size();
    if (!dst || dst_cap < total || !g_sb.rom.prg) return false;

    SkyburnerSavePayload payload;
    memset(&payload, 0, sizeof(payload));
    payload.cpu = cpu;
    memcpy(payload.ram, g_sb.ram, sizeof(payload.ram));
    memcpy(payload.wram, g_sb.wram, sizeof(payload.wram));
    payload.cpu_data_bus = g_sb.cpu_data_bus;
    payload.mapper = g_sb.mapper;
    payload.ppu = g_sb.ppu;
    payload.apu = g_sb.apu;
    payload.input = g_sb.input;
    payload.stats = g_sb.stats;
    payload.hw_frame_done = hw_frame_done ? 1u : 0u;
    payload.hw_observe_hit = hw_observe_hit ? 1u : 0u;
    payload.hw_frame_end_hit = hw_frame_end_hit ? 1u : 0u;
    payload.cyc_hook_hit = cyc_hook_hit ? 1u : 0u;
    payload.hw_observe_line = hw_observe_line;
    payload.hw_dma_stalls = hw_dma_stalls;
    payload.cyc_hook_passed = cyc_hook_passed;
    payload.cyc_trace_enabled = cyc_trace_enabled ? 1u : 0u;
    payload.cyc_trace_cycle = cyc_trace_cycle;
    payload.cyc_trace_hash = cyc_trace_hash;
    payload.coop = *coop_get_state();
    payload.wide = *wide_playfield_get_state();

    SkyburnerSaveHeader hdr;
    memset(&hdr, 0, sizeof(hdr));
    memcpy(hdr.magic, "SBST", 4);
    hdr.version = SKYBURNER_SAVESTATE_VERSION;
    hdr.payload_size = (uint32_t)sizeof(SkyburnerSavePayload);
    hdr.payload_crc32 = skyburner_crc32((const uint8_t *)&payload, sizeof(payload));
    memcpy(hdr.rom_sha256, g_sb.rom.file_sha256, sizeof(hdr.rom_sha256));
    hdr.socd_neutral = g_sb.input.socd_neutral ? 1u : 0u;
    hdr.hooks_enabled = skyburner_game_hooks_enabled() ? 1u : 0u;
    hdr.rom_prg_crc32 = g_sb.rom.prg_crc32;
    hdr.rom_chr_crc32 = g_sb.rom.chr_crc32;
    hdr.recomp_prg_hash = cyc_native_prg_hash;
    hdr.recomp_cart_hash = cyc_native_cart_hash;
    hdr.cheats_hash = cheats_config_hash();

    memcpy(dst, &hdr, sizeof(hdr));
    memcpy(dst + sizeof(hdr), &payload, sizeof(payload));
    if (out_written) *out_written = total;
    return true;
}

bool savestate_load_buffer(const uint8_t *src, size_t src_len, char *err_buf, size_t err_cap) {
    if (!src || src_len < sizeof(SkyburnerSaveHeader)) {
        set_err(err_buf, err_cap, "Save state buffer is smaller than header.");
        return false;
    }
    if (!g_sb.rom.prg) {
        set_err(err_buf, err_cap, "No active ROM loaded for save state validation.");
        return false;
    }

    SkyburnerSaveHeader hdr;
    memcpy(&hdr, src, sizeof(hdr));
    if (memcmp(hdr.magic, "SBST", 4) != 0) {
        set_err(err_buf, err_cap, "Invalid save state magic header.");
        return false;
    }
    if (hdr.version != SKYBURNER_SAVESTATE_VERSION) {
        set_err(err_buf, err_cap, "Unsupported save state version.");
        return false;
    }
    if (hdr.payload_size != (uint32_t)sizeof(SkyburnerSavePayload) ||
        src_len != sizeof(SkyburnerSaveHeader) + sizeof(SkyburnerSavePayload)) {
        set_err(err_buf, err_cap, "Save state payload size mismatch or truncated file.");
        return false;
    }
    if (hdr.recomp_prg_hash != cyc_native_prg_hash || hdr.recomp_cart_hash != cyc_native_cart_hash) {
        set_err(err_buf, err_cap, "Save state build identity does not match running executable.");
        return false;
    }
    if (memcmp(hdr.rom_sha256, g_sb.rom.file_sha256, 65) != 0 ||
        hdr.rom_prg_crc32 != g_sb.rom.prg_crc32 ||
        hdr.rom_chr_crc32 != g_sb.rom.chr_crc32) {
        set_err(err_buf, err_cap, "Save state ROM identity does not match loaded ROM.");
        return false;
    }
    if ((hdr.socd_neutral != 0) != g_sb.input.socd_neutral) {
        set_err(err_buf, err_cap, "Save state SOCD configuration mismatches current session.");
        return false;
    }
    if (hdr.cheats_hash != cheats_config_hash()) {
        set_err(err_buf, err_cap, "Save state active cheats/mods configuration mismatches current session.");
        return false;
    }

    SkyburnerSavePayload payload;
    memcpy(&payload, src + sizeof(hdr), sizeof(payload));
    uint32_t actual_crc = skyburner_crc32((const uint8_t *)&payload, sizeof(payload));
    if (actual_crc != hdr.payload_crc32) {
        set_err(err_buf, err_cap, "Save state CRC32 mismatch (corrupt data).");
        return false;
    }

    /* Validation passed completely; apply transactionally. */
    cpu = payload.cpu;
    memcpy(g_sb.ram, payload.ram, sizeof(g_sb.ram));
    memcpy(g_sb.wram, payload.wram, sizeof(g_sb.wram));
    g_sb.cpu_data_bus = payload.cpu_data_bus;
    g_sb.mapper = payload.mapper;
    g_sb.ppu = payload.ppu;
    g_sb.apu = payload.apu;
    g_sb.input = payload.input;
    g_sb.stats = payload.stats;
    hw_frame_done = payload.hw_frame_done != 0;
    hw_observe_hit = payload.hw_observe_hit != 0;
    hw_frame_end_hit = payload.hw_frame_end_hit != 0;
    cyc_hook_hit = payload.cyc_hook_hit != 0;
    hw_observe_line = payload.hw_observe_line;
    hw_dma_stalls = payload.hw_dma_stalls;
    cyc_hook_passed = payload.cyc_hook_passed;
    cyc_trace_enabled = payload.cyc_trace_enabled != 0;
    cyc_trace_cycle = payload.cyc_trace_cycle;
    cyc_trace_hash = payload.cyc_trace_hash;
    coop_restore_state(&payload.coop);
    wide_playfield_restore_state(&payload.wide);
    return true;
}

bool savestate_save_file(const char *path, char *err_buf, size_t err_cap) {
    if (!path) {
        set_err(err_buf, err_cap, "Invalid save state path.");
        return false;
    }
    size_t sz = savestate_serialized_size();
    uint8_t *buf = (uint8_t *)malloc(sz);
    if (!buf) {
        set_err(err_buf, err_cap, "Out of memory allocating save state buffer.");
        return false;
    }
    size_t written = 0;
    if (!savestate_save_buffer(buf, sz, &written)) {
        free(buf);
        set_err(err_buf, err_cap, "Failed to serialize machine state.");
        return false;
    }
    FILE *fp = fopen(path, "wb");
    if (!fp) {
        free(buf);
        set_err(err_buf, err_cap, "Unable to open save state file for writing.");
        return false;
    }
    bool ok = (fwrite(buf, 1, written, fp) == written);
    fclose(fp);
    free(buf);
    if (!ok) {
        set_err(err_buf, err_cap, "Short write saving state file.");
        return false;
    }
    return true;
}

static void downsample_thumb_64x60(const uint32_t *fb_256x240, uint32_t *out_thumb) {
    for (uint32_t ty = 0; ty < SKYBURNER_THUMB_HEIGHT; ++ty) {
        uint32_t sy_base = ty * 4u;
        for (uint32_t tx = 0; tx < SKYBURNER_THUMB_WIDTH; ++tx) {
            uint32_t sx_base = tx * 4u;
            uint32_t sum_r = 0;
            uint32_t sum_g = 0;
            uint32_t sum_b = 0;
            for (uint32_t dy = 0; dy < 4u; ++dy) {
                const uint32_t *row = fb_256x240 + (sy_base + dy) * NES_PPU_WIDTH + sx_base;
                for (uint32_t dx = 0; dx < 4u; ++dx) {
                    uint32_t px = row[dx];
                    sum_r += (px >> 16) & 0xFFu;
                    sum_g += (px >> 8) & 0xFFu;
                    sum_b += px & 0xFFu;
                }
            }
            out_thumb[ty * SKYBURNER_THUMB_WIDTH + tx] =
                0xFF000000u | ((sum_r >> 4) << 16) | ((sum_g >> 4) << 8) | (sum_b >> 4);
        }
    }
}

bool savestate_inspect_buffer(const uint8_t *src, size_t src_len,
                              SkyburnerSaveSlotInfo *out_info,
                              uint32_t *out_thumb_argb64x60) {
    if (!out_info) return false;
    memset(out_info, 0, sizeof(*out_info));
    out_info->exists = true;

    if (!src || src_len < sizeof(SkyburnerSaveHeader)) {
        set_err(out_info->status_reason, sizeof(out_info->status_reason), "Invalid format");
        return false;
    }

    SkyburnerSaveHeader hdr;
    memcpy(&hdr, src, sizeof(hdr));
    out_info->version = hdr.version;
    if (memcmp(hdr.magic, "SBST", 4) != 0) {
        set_err(out_info->status_reason, sizeof(out_info->status_reason), "Invalid format");
        return false;
    }
    if (hdr.version != SKYBURNER_SAVESTATE_VERSION) {
        set_err(out_info->status_reason, sizeof(out_info->status_reason), "Version mismatch");
        return false;
    }
    if (hdr.payload_size != (uint32_t)sizeof(SkyburnerSavePayload) ||
        src_len != sizeof(SkyburnerSaveHeader) + sizeof(SkyburnerSavePayload)) {
        set_err(out_info->status_reason, sizeof(out_info->status_reason), "Truncated file");
        return false;
    }

    SkyburnerSavePayload *payload = (SkyburnerSavePayload *)malloc(sizeof(SkyburnerSavePayload));
    if (!payload) {
        set_err(out_info->status_reason, sizeof(out_info->status_reason), "Out of memory");
        return false;
    }
    memcpy(payload, src + sizeof(hdr), sizeof(*payload));

    uint32_t actual_crc = skyburner_crc32((const uint8_t *)payload, sizeof(*payload));
    if (actual_crc != hdr.payload_crc32) {
        free(payload);
        set_err(out_info->status_reason, sizeof(out_info->status_reason), "CRC32 corrupt");
        return false;
    }

    out_info->valid_format = true;
    out_info->frames_executed = payload->stats.frames_executed;
    out_info->cheats_hash = hdr.cheats_hash;
    out_info->socd_neutral = (hdr.socd_neutral != 0);
    out_info->hooks_enabled = (hdr.hooks_enabled != 0);

    if (!g_sb.rom.prg) {
        out_info->compatible = false;
        set_err(out_info->status_reason, sizeof(out_info->status_reason), "No ROM loaded");
    } else if (hdr.recomp_prg_hash != cyc_native_prg_hash ||
               hdr.recomp_cart_hash != cyc_native_cart_hash) {
        out_info->compatible = false;
        set_err(out_info->status_reason, sizeof(out_info->status_reason), "Build mismatch");
    } else if (memcmp(hdr.rom_sha256, g_sb.rom.file_sha256, 65) != 0 ||
               hdr.rom_prg_crc32 != g_sb.rom.prg_crc32 ||
               hdr.rom_chr_crc32 != g_sb.rom.chr_crc32) {
        out_info->compatible = false;
        set_err(out_info->status_reason, sizeof(out_info->status_reason), "ROM mismatch");
    } else if ((hdr.socd_neutral != 0) != g_sb.input.socd_neutral) {
        out_info->compatible = false;
        set_err(out_info->status_reason, sizeof(out_info->status_reason), "SOCD mismatch");
    } else if (hdr.cheats_hash != cheats_config_hash()) {
        out_info->compatible = false;
        set_err(out_info->status_reason, sizeof(out_info->status_reason), "Cheats mismatch");
    } else {
        out_info->compatible = true;
        set_err(out_info->status_reason, sizeof(out_info->status_reason), "Ready");
    }

    if (g_sb.rom.verified_japan_rev &&
        memcmp(hdr.rom_sha256, g_sb.rom.file_sha256, 65) == 0) {
        uint8_t demo = payload->ram[AB_RAM_DEMO_FLAG];
        uint8_t stg = payload->ram[AB_RAM_STAGE];
        if (demo == 0u && stg <= 24u) {
            out_info->has_ab_hud = true;
            out_info->ab_stage = (uint8_t)(stg + 1u);
            out_info->ab_lives = payload->ram[AB_RAM_LIVES];
            out_info->ab_missiles = payload->ram[AB_RAM_MISSILES];
            out_info->ab_score =
                (uint32_t)payload->ram[AB_RAM_SCORE_B0] |
                ((uint32_t)payload->ram[AB_RAM_SCORE_B0 + 1] << 8) |
                ((uint32_t)payload->ram[AB_RAM_SCORE_B0 + 2] << 16) |
                ((uint32_t)payload->ram[AB_RAM_SCORE_B0 + 3] << 24);
        }
    }

    if (out_thumb_argb64x60) {
        downsample_thumb_64x60(payload->ppu.framebuffer, out_thumb_argb64x60);
    }

    free(payload);
    return true;
}

bool savestate_inspect_file(const char *path,
                            SkyburnerSaveSlotInfo *out_info,
                            uint32_t *out_thumb_argb64x60) {
    if (!out_info) return false;
    memset(out_info, 0, sizeof(*out_info));
    if (!path || !path[0]) {
        set_err(out_info->status_reason, sizeof(out_info->status_reason), "Empty");
        return false;
    }

    FILE *fp = fopen(path, "rb");
    if (!fp) {
        out_info->exists = false;
        set_err(out_info->status_reason, sizeof(out_info->status_reason), "Empty");
        return false;
    }

    out_info->exists = true;
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        set_err(out_info->status_reason, sizeof(out_info->status_reason), "Read error");
        return false;
    }
    long len_long = ftell(fp);
    if (len_long <= 0 || fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        set_err(out_info->status_reason, sizeof(out_info->status_reason), "Invalid format");
        return false;
    }
    size_t len = (size_t)len_long;
    uint8_t *buf = (uint8_t *)malloc(len);
    if (!buf) {
        fclose(fp);
        set_err(out_info->status_reason, sizeof(out_info->status_reason), "Out of memory");
        return false;
    }
    if (fread(buf, 1, len, fp) != len) {
        free(buf);
        fclose(fp);
        set_err(out_info->status_reason, sizeof(out_info->status_reason), "Read error");
        return false;
    }
    fclose(fp);

    bool ok = savestate_inspect_buffer(buf, len, out_info, out_thumb_argb64x60);
    free(buf);
    return ok;
}

bool savestate_load_file(const char *path, char *err_buf, size_t err_cap) {
    if (!path) {
        set_err(err_buf, err_cap, "Invalid save state path.");
        return false;
    }
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        set_err(err_buf, err_cap, "Unable to open save state file.");
        return false;
    }
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        set_err(err_buf, err_cap, "Failed to seek save state file.");
        return false;
    }
    long len_long = ftell(fp);
    if (len_long <= 0 || fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        set_err(err_buf, err_cap, "Invalid or empty save state file.");
        return false;
    }
    size_t len = (size_t)len_long;
    uint8_t *buf = (uint8_t *)malloc(len);
    if (!buf) {
        fclose(fp);
        set_err(err_buf, err_cap, "Out of memory reading save state file.");
        return false;
    }
    if (fread(buf, 1, len, fp) != len) {
        free(buf);
        fclose(fp);
        set_err(err_buf, err_cap, "Short read loading save state file.");
        return false;
    }
    fclose(fp);
    bool ok = savestate_load_buffer(buf, len, err_buf, err_cap);
    free(buf);
    return ok;
}
