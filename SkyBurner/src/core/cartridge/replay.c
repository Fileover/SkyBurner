#include "replay.h"
#include "cheats.h"
#include "controller_input.h"
#include "cyc_recomp.h"
#include "machine.h"
#include "rom_identity.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void set_err(char *err_buf, size_t err_cap, const char *msg) {
    if (err_buf && err_cap > 0) snprintf(err_buf, err_cap, "%s", msg);
}

static uint32_t compute_payload_crc(const SkyburnerReplay *rep) {
    uint32_t crc = 0;
    size_t f_bytes = rep->header.frame_count * sizeof(SkyburnerReplayFrame);
    size_t c_bytes = rep->header.checkpoint_count * sizeof(SkyburnerReplayCheckpoint);
    uint8_t *tmp = (uint8_t *)malloc(f_bytes + c_bytes + 1u);
    if (!tmp) return 0;
    if (f_bytes > 0) memcpy(tmp, rep->frames, f_bytes);
    if (c_bytes > 0) memcpy(tmp + f_bytes, rep->checkpoints, c_bytes);
    crc = skyburner_crc32(tmp, f_bytes + c_bytes);
    free(tmp);
    return crc;
}

void replay_init(SkyburnerReplay *rep, uint32_t checkpoint_interval, bool socd_neutral, bool hooks_enabled) {
    if (!rep) return;
    memset(rep, 0, sizeof(*rep));
    memcpy(rep->header.magic, "SBRP", 4);
    rep->header.version = SKYBURNER_REPLAY_VERSION;
    if (g_sb.rom.prg) {
        memcpy(rep->header.rom_sha256, g_sb.rom.file_sha256, sizeof(rep->header.rom_sha256));
    }
    rep->header.socd_neutral = socd_neutral ? 1u : 0u;
    rep->header.hooks_enabled = hooks_enabled ? 1u : 0u;
    rep->header.recomp_prg_hash = cyc_native_prg_hash;
    rep->header.recomp_cart_hash = cyc_native_cart_hash;
    rep->header.cheats_hash = cheats_config_hash();
    rep->header.checkpoint_interval = checkpoint_interval ? checkpoint_interval : 60u;
}

void replay_free(SkyburnerReplay *rep) {
    if (!rep) return;
    free(rep->frames);
    free(rep->checkpoints);
    memset(rep, 0, sizeof(*rep));
}

static bool push_checkpoint(SkyburnerReplay *rep, uint32_t frame, uint64_t digest, uint32_t fb_crc32) {
    if (rep->header.checkpoint_count > 0 &&
        rep->checkpoints[rep->header.checkpoint_count - 1u].frame == frame) {
        return true;
    }
    if (rep->header.checkpoint_count >= rep->checkpoint_cap) {
        size_t next_cap = rep->checkpoint_cap ? rep->checkpoint_cap * 2u : 32u;
        SkyburnerReplayCheckpoint *p = (SkyburnerReplayCheckpoint *)realloc(
            rep->checkpoints, next_cap * sizeof(SkyburnerReplayCheckpoint));
        if (!p) return false;
        rep->checkpoints = p;
        rep->checkpoint_cap = next_cap;
    }
    SkyburnerReplayCheckpoint *cp = &rep->checkpoints[rep->header.checkpoint_count++];
    cp->frame = frame;
    cp->fb_crc32 = fb_crc32;
    cp->state_digest = digest;
    return true;
}

bool replay_record_frame(SkyburnerReplay *rep, uint8_t p1, uint8_t p2,
                         uint32_t frame_after_step, uint64_t digest, uint32_t fb_crc32) {
    if (!rep) return false;
    if (rep->header.frame_count >= rep->frame_cap) {
        size_t next_cap = rep->frame_cap ? rep->frame_cap * 2u : 256u;
        SkyburnerReplayFrame *p = (SkyburnerReplayFrame *)realloc(
            rep->frames, next_cap * sizeof(SkyburnerReplayFrame));
        if (!p) return false;
        rep->frames = p;
        rep->frame_cap = next_cap;
    }
    rep->frames[rep->header.frame_count].p1 = p1;
    rep->frames[rep->header.frame_count].p2 = p2;
    rep->header.frame_count++;

    if (rep->header.checkpoint_interval > 0 &&
        (frame_after_step % rep->header.checkpoint_interval) == 0) {
        return push_checkpoint(rep, frame_after_step, digest, fb_crc32);
    }
    return true;
}

bool replay_finalize(SkyburnerReplay *rep, uint32_t frame_after_step, uint64_t digest, uint32_t fb_crc32) {
    if (!rep) return false;
    if (frame_after_step > 0) {
        if (!push_checkpoint(rep, frame_after_step, digest, fb_crc32)) return false;
    }
    rep->header.payload_crc32 = compute_payload_crc(rep);
    return true;
}

bool replay_save_file(const SkyburnerReplay *rep, const char *path, char *err_buf, size_t err_cap) {
    if (!rep || !path) {
        set_err(err_buf, err_cap, "Invalid replay save arguments.");
        return false;
    }
    SkyburnerReplayHeader hdr = rep->header;
    hdr.payload_crc32 = compute_payload_crc(rep);

    FILE *fp = fopen(path, "wb");
    if (!fp) {
        set_err(err_buf, err_cap, "Unable to open replay file for writing.");
        return false;
    }
    bool ok = (fwrite(&hdr, sizeof(hdr), 1, fp) == 1);
    if (ok && hdr.frame_count > 0) {
        ok = (fwrite(rep->frames, sizeof(SkyburnerReplayFrame), hdr.frame_count, fp) == hdr.frame_count);
    }
    if (ok && hdr.checkpoint_count > 0) {
        ok = (fwrite(rep->checkpoints, sizeof(SkyburnerReplayCheckpoint), hdr.checkpoint_count, fp) == hdr.checkpoint_count);
    }
    fclose(fp);
    if (!ok) {
        set_err(err_buf, err_cap, "Short write saving replay file.");
        return false;
    }
    return true;
}

bool replay_load_file(const char *path, SkyburnerReplay *out_rep, char *err_buf, size_t err_cap) {
    if (!path || !out_rep) {
        set_err(err_buf, err_cap, "Invalid replay load arguments.");
        return false;
    }
    memset(out_rep, 0, sizeof(*out_rep));

    FILE *fp = fopen(path, "rb");
    if (!fp) {
        set_err(err_buf, err_cap, "Unable to open replay file.");
        return false;
    }
    SkyburnerReplayHeader hdr;
    if (fread(&hdr, sizeof(hdr), 1, fp) != 1) {
        fclose(fp);
        set_err(err_buf, err_cap, "Replay file is smaller than header.");
        return false;
    }
    if (memcmp(hdr.magic, "SBRP", 4) != 0 || hdr.version != SKYBURNER_REPLAY_VERSION) {
        fclose(fp);
        set_err(err_buf, err_cap, "Invalid or unsupported replay file header.");
        return false;
    }
    if (hdr.frame_count > 3600000u || hdr.checkpoint_count > 1000000u) {
        fclose(fp);
        set_err(err_buf, err_cap, "Replay header frame/checkpoint count out of bounds.");
        return false;
    }

    SkyburnerReplay tmp;
    memset(&tmp, 0, sizeof(tmp));
    tmp.header = hdr;
    if (hdr.frame_count > 0) {
        tmp.frames = (SkyburnerReplayFrame *)malloc(hdr.frame_count * sizeof(SkyburnerReplayFrame));
        if (!tmp.frames ||
            fread(tmp.frames, sizeof(SkyburnerReplayFrame), hdr.frame_count, fp) != hdr.frame_count) {
            fclose(fp);
            replay_free(&tmp);
            set_err(err_buf, err_cap, "Truncated or unreadable replay frame data.");
            return false;
        }
        tmp.frame_cap = hdr.frame_count;
    }
    if (hdr.checkpoint_count > 0) {
        tmp.checkpoints = (SkyburnerReplayCheckpoint *)malloc(
            hdr.checkpoint_count * sizeof(SkyburnerReplayCheckpoint));
        if (!tmp.checkpoints ||
            fread(tmp.checkpoints, sizeof(SkyburnerReplayCheckpoint), hdr.checkpoint_count, fp) != hdr.checkpoint_count) {
            fclose(fp);
            replay_free(&tmp);
            set_err(err_buf, err_cap, "Truncated or unreadable replay checkpoints.");
            return false;
        }
        tmp.checkpoint_cap = hdr.checkpoint_count;
    }
    fclose(fp);

    if (compute_payload_crc(&tmp) != hdr.payload_crc32) {
        replay_free(&tmp);
        set_err(err_buf, err_cap, "Replay CRC32 mismatch (corrupt file).");
        return false;
    }

    *out_rep = tmp;
    return true;
}

bool replay_verify_playback(const SkyburnerReplay *rep, bool trace_enabled,
                            uint32_t *out_desync_frame, char *err_buf, size_t err_cap) {
    if (out_desync_frame) *out_desync_frame = 0;
    if (!rep || !g_sb.rom.prg) {
        set_err(err_buf, err_cap, "Replay playback requires a loaded ROM.");
        return false;
    }
    if (rep->header.recomp_prg_hash != cyc_native_prg_hash ||
        rep->header.recomp_cart_hash != cyc_native_cart_hash) {
        set_err(err_buf, err_cap, "Replay build identity does not match running executable.");
        return false;
    }
    if (memcmp(rep->header.rom_sha256, g_sb.rom.file_sha256, 65) != 0) {
        set_err(err_buf, err_cap, "Replay ROM SHA-256 does not match loaded ROM.");
        return false;
    }
    if (rep->header.cheats_hash != cheats_config_hash()) {
        set_err(err_buf, err_cap, "Replay active cheats/mods configuration does not match current session.");
        return false;
    }

    machine_reset(rep->header.socd_neutral != 0, trace_enabled);

    size_t cp_idx = 0;
    for (uint32_t f = 0; f < rep->header.frame_count; ++f) {
        controller_set_buttons(&g_sb.input, 0, rep->frames[f].p1);
        controller_set_buttons(&g_sb.input, 1, rep->frames[f].p2);
        if (!machine_step_frame(250000u)) {
            if (out_desync_frame) *out_desync_frame = f + 1u;
            set_err(err_buf, err_cap, "Machine jammed or timed out during replay playback.");
            return false;
        }
        uint32_t frame_num = f + 1u;
        while (cp_idx < rep->header.checkpoint_count &&
               rep->checkpoints[cp_idx].frame == frame_num) {
            uint64_t digest = machine_state_digest();
            uint32_t fb_crc = machine_framebuffer_crc32();
            if (digest != rep->checkpoints[cp_idx].state_digest ||
                fb_crc != rep->checkpoints[cp_idx].fb_crc32) {
                if (out_desync_frame) *out_desync_frame = frame_num;
                if (err_buf && err_cap > 0) {
                    snprintf(err_buf, err_cap,
                             "Replay desync at frame %u (expected digest=0x%016llX fb=0x%08X, "
                             "got digest=0x%016llX fb=0x%08X).",
                             frame_num,
                             (unsigned long long)rep->checkpoints[cp_idx].state_digest,
                             rep->checkpoints[cp_idx].fb_crc32,
                             (unsigned long long)digest,
                             fb_crc);
                }
                return false;
            }
            cp_idx++;
        }
    }
    return true;
}
