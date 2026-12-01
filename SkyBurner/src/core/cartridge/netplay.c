#include "netplay.h"
#include "cheats.h"
#include "controller_input.h"
#include "cyc_recomp.h"
#include "game.h"
#include "machine.h"
#include "rom_identity.h"
#include "savestate.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void set_err(char *err_buf, size_t err_cap, const char *msg) {
    if (err_buf && err_cap > 0) snprintf(err_buf, err_cap, "%s", msg);
}

static void write_u16_le(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static void write_u32_le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void write_u64_le(uint8_t *p, uint64_t v) {
    for (int i = 0; i < 8; ++i) {
        p[i] = (uint8_t)((v >> (i * 8)) & 0xFFu);
    }
}

static uint16_t read_u16_le(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t read_u32_le(const uint8_t *p) {
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static uint64_t read_u64_le(const uint8_t *p) {
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) {
        v |= ((uint64_t)p[i]) << (i * 8);
    }
    return v;
}

void netplay_build_local_handshake(uint8_t local_seat, uint8_t input_delay, uint8_t max_rollback,
                                   uint8_t gameplay_mode, SkyburnerNetHandshake *out_hs) {
    if (!out_hs) return;
    memset(out_hs, 0, sizeof(*out_hs));
    out_hs->protocol_version = SKYBURNER_NETPLAY_PROTOCOL_VER;
    out_hs->recomp_prg_hash = cyc_native_prg_hash;
    out_hs->recomp_cart_hash = cyc_native_cart_hash;
    if (g_sb.rom.prg) {
        memcpy(out_hs->rom_sha256, g_sb.rom.file_sha256, sizeof(out_hs->rom_sha256));
        out_hs->rom_prg_crc32 = g_sb.rom.prg_crc32;
        out_hs->rom_chr_crc32 = g_sb.rom.chr_crc32;
    }
    out_hs->cheats_hash = cheats_config_hash();
    out_hs->gameplay_mode = gameplay_mode;
    out_hs->player_count = SKYBURNER_NETPLAY_MAX_PLAYERS;
    out_hs->local_seat = local_seat;
    out_hs->socd_neutral = g_sb.input.socd_neutral ? 1u : 0u;
    out_hs->hooks_enabled = skyburner_game_hooks_enabled() ? 1u : 0u;
    out_hs->input_delay = (input_delay <= SKYBURNER_NETPLAY_MAX_DELAY)
        ? input_delay : SKYBURNER_NETPLAY_MAX_DELAY;
    out_hs->max_rollback = (max_rollback >= 1u && max_rollback <= SKYBURNER_NETPLAY_MAX_ROLLBACK)
        ? max_rollback : SKYBURNER_NETPLAY_MAX_ROLLBACK;
}

bool netplay_validate_handshake(const SkyburnerNetHandshake *local_hs,
                                const SkyburnerNetHandshake *remote_hs,
                                char *err_buf, size_t err_cap) {
    if (!local_hs || !remote_hs) {
        set_err(err_buf, err_cap, "Invalid handshake pointer.");
        return false;
    }
    if (local_hs->protocol_version != SKYBURNER_NETPLAY_PROTOCOL_VER ||
        remote_hs->protocol_version != SKYBURNER_NETPLAY_PROTOCOL_VER ||
        remote_hs->protocol_version != local_hs->protocol_version) {
        set_err(err_buf, err_cap, "Netplay protocol version mismatch.");
        return false;
    }
    if (remote_hs->recomp_prg_hash != local_hs->recomp_prg_hash ||
        remote_hs->recomp_cart_hash != local_hs->recomp_cart_hash) {
        set_err(err_buf, err_cap, "Netplay build identity (recomp hashes) mismatch.");
        return false;
    }
    if (memcmp(remote_hs->rom_sha256, local_hs->rom_sha256, 65) != 0 ||
        remote_hs->rom_prg_crc32 != local_hs->rom_prg_crc32 ||
        remote_hs->rom_chr_crc32 != local_hs->rom_chr_crc32) {
        set_err(err_buf, err_cap, "Netplay ROM revision/SHA-256 mismatch.");
        return false;
    }
    if (remote_hs->cheats_hash != local_hs->cheats_hash) {
        if (err_buf && err_cap > 0) {
            snprintf(err_buf, err_cap,
                     "Netplay cheats_config_hash mismatch (local=0x%08X remote=0x%08X).",
                     local_hs->cheats_hash, remote_hs->cheats_hash);
        }
        return false;
    }
    if (remote_hs->socd_neutral != local_hs->socd_neutral) {
        set_err(err_buf, err_cap, "Netplay SOCD policy mismatch.");
        return false;
    }
    if (remote_hs->hooks_enabled != local_hs->hooks_enabled) {
        set_err(err_buf, err_cap, "Netplay hooks_enabled policy mismatch.");
        return false;
    }
    if (remote_hs->gameplay_mode != local_hs->gameplay_mode) {
        set_err(err_buf, err_cap, "Netplay gameplay mode mismatch.");
        return false;
    }
    if (local_hs->player_count != SKYBURNER_NETPLAY_MAX_PLAYERS ||
        remote_hs->player_count != local_hs->player_count) {
        set_err(err_buf, err_cap, "Netplay player count mismatch (expected 2).");
        return false;
    }
    if (local_hs->local_seat >= SKYBURNER_NETPLAY_MAX_PLAYERS ||
        remote_hs->local_seat >= SKYBURNER_NETPLAY_MAX_PLAYERS ||
        remote_hs->local_seat == local_hs->local_seat) {
        set_err(err_buf, err_cap, "Netplay invalid or colliding player seat assignment.");
        return false;
    }
    if (local_hs->input_delay > SKYBURNER_NETPLAY_MAX_DELAY ||
        remote_hs->input_delay > SKYBURNER_NETPLAY_MAX_DELAY ||
        local_hs->max_rollback < 1u || local_hs->max_rollback > SKYBURNER_NETPLAY_MAX_ROLLBACK ||
        remote_hs->max_rollback < 1u || remote_hs->max_rollback > SKYBURNER_NETPLAY_MAX_ROLLBACK) {
        set_err(err_buf, err_cap, "Netplay input_delay or max_rollback out of bounds.");
        return false;
    }
    return true;
}

bool netplay_is_online(const SkyburnerNetSession *s) {
    if (!s) return false;
    return s->state == SB_NET_STATE_HANDSHAKE || s->state == SB_NET_STATE_RUNNING;
}

bool netplay_allows_savestate(const SkyburnerNetSession *s) {
    return !netplay_is_online(s);
}

bool netplay_allows_rewind(const SkyburnerNetSession *s) {
    return !netplay_is_online(s);
}

bool netplay_allows_cheat_mutation(const SkyburnerNetSession *s) {
    return !netplay_is_online(s);
}

bool netplay_allows_socd_mutation(const SkyburnerNetSession *s) {
    return !netplay_is_online(s);
}

static size_t encode_hello_payload(const SkyburnerNetHandshake *hs, uint8_t *p) {
    size_t off = 0;
    write_u32_le(p + off, hs->protocol_version); off += 4;
    write_u32_le(p + off, hs->recomp_prg_hash);  off += 4;
    write_u32_le(p + off, hs->recomp_cart_hash); off += 4;
    memcpy(p + off, hs->rom_sha256, 65);         off += 65;
    write_u32_le(p + off, hs->rom_prg_crc32);    off += 4;
    write_u32_le(p + off, hs->rom_chr_crc32);    off += 4;
    write_u32_le(p + off, hs->cheats_hash);      off += 4;
    p[off++] = hs->gameplay_mode;
    p[off++] = hs->player_count;
    p[off++] = hs->local_seat;
    p[off++] = hs->socd_neutral;
    p[off++] = hs->hooks_enabled;
    p[off++] = hs->input_delay;
    p[off++] = hs->max_rollback;
    return off; /* 96 bytes */
}

static bool decode_hello_payload(const uint8_t *p, uint16_t len, SkyburnerNetHandshake *out_hs) {
    if (len != 96u) return false;
    size_t off = 0;
    memset(out_hs, 0, sizeof(*out_hs));
    out_hs->protocol_version = read_u32_le(p + off); off += 4;
    out_hs->recomp_prg_hash  = read_u32_le(p + off); off += 4;
    out_hs->recomp_cart_hash = read_u32_le(p + off); off += 4;
    memcpy(out_hs->rom_sha256, p + off, 65);         off += 65;
    out_hs->rom_sha256[64] = '\0';
    out_hs->rom_prg_crc32    = read_u32_le(p + off); off += 4;
    out_hs->rom_chr_crc32    = read_u32_le(p + off); off += 4;
    out_hs->cheats_hash      = read_u32_le(p + off); off += 4;
    out_hs->gameplay_mode    = p[off++];
    out_hs->player_count     = p[off++];
    out_hs->local_seat       = p[off++];
    out_hs->socd_neutral     = p[off++];
    out_hs->hooks_enabled    = p[off++];
    out_hs->input_delay      = p[off++];
    out_hs->max_rollback     = p[off++];
    return true;
}

bool netplay_packet_encode(const SkyburnerNetPacket *pkt, uint8_t *dst, size_t dst_cap, size_t *out_len) {
    if (!pkt || !dst) return false;
    uint8_t payload[SKYBURNER_NETPLAY_MAX_PACKET];
    uint16_t plen = 0;

    switch (pkt->type) {
    case SB_NET_PKT_HELLO:
    case SB_NET_PKT_HELLO_ACK:
        plen = (uint16_t)encode_hello_payload(&pkt->hello, payload);
        break;
    case SB_NET_PKT_INPUT:
        if (pkt->input.count == 0 || pkt->input.count > SKYBURNER_NETPLAY_INPUT_REDUNDANCY) {
            return false;
        }
        payload[0] = pkt->input.seat;
        write_u32_le(payload + 1, pkt->input.latest_frame);
        write_u32_le(payload + 5, pkt->input.ack_frame);
        payload[9] = pkt->input.count;
        for (uint8_t i = 0; i < pkt->input.count; ++i) {
            payload[10u + i] = pkt->input.buttons[i];
        }
        plen = (uint16_t)(10u + pkt->input.count);
        break;
    case SB_NET_PKT_SYNC_CHECK:
        write_u32_le(payload + 0, pkt->sync_check.frame);
        write_u64_le(payload + 4, pkt->sync_check.state_digest);
        write_u32_le(payload + 12, pkt->sync_check.fb_crc32);
        write_u32_le(payload + 16, pkt->sync_check.cheats_hash);
        plen = 20u;
        break;
    case SB_NET_PKT_DISCONNECT:
        memcpy(payload, pkt->disconnect.reason, 64);
        payload[63] = '\0';
        plen = 64u;
        break;
    default:
        return false;
    }

    size_t total = 8u + (size_t)plen + 4u;
    if (total > SKYBURNER_NETPLAY_MAX_PACKET || dst_cap < total) return false;

    memcpy(dst, SKYBURNER_NETPLAY_MAGIC, 4);
    dst[4] = (uint8_t)SKYBURNER_NETPLAY_PROTOCOL_VER;
    dst[5] = (uint8_t)pkt->type;
    write_u16_le(dst + 6, plen);
    memcpy(dst + 8, payload, plen);
    uint32_t crc = skyburner_crc32(dst, 8u + (size_t)plen);
    write_u32_le(dst + 8u + plen, crc);
    if (out_len) *out_len = total;
    return true;
}

bool netplay_packet_decode(const uint8_t *src, size_t src_len, SkyburnerNetPacket *out_pkt,
                           char *err_buf, size_t err_cap) {
    if (!src || !out_pkt || src_len < 12u || src_len > SKYBURNER_NETPLAY_MAX_PACKET) {
        set_err(err_buf, err_cap, "Netplay packet length out of bounds.");
        return false;
    }
    if (memcmp(src, SKYBURNER_NETPLAY_MAGIC, 4) != 0) {
        set_err(err_buf, err_cap, "Invalid netplay packet magic.");
        return false;
    }
    if (src[4] != (uint8_t)SKYBURNER_NETPLAY_PROTOCOL_VER) {
        set_err(err_buf, err_cap, "Unsupported netplay packet protocol version.");
        return false;
    }

    uint8_t ptype = src[5];
    uint16_t plen = read_u16_le(src + 6);
    if (src_len != 8u + (size_t)plen + 4u) {
        set_err(err_buf, err_cap, "Netplay packet payload length mismatch.");
        return false;
    }

    uint32_t expected_crc = read_u32_le(src + 8u + plen);
    uint32_t actual_crc = skyburner_crc32(src, 8u + (size_t)plen);
    if (actual_crc != expected_crc) {
        set_err(err_buf, err_cap, "Netplay packet CRC32 mismatch.");
        return false;
    }

    memset(out_pkt, 0, sizeof(*out_pkt));
    out_pkt->type = (SkyburnerNetPacketType)ptype;
    const uint8_t *p = src + 8;

    switch (out_pkt->type) {
    case SB_NET_PKT_HELLO:
    case SB_NET_PKT_HELLO_ACK:
        if (!decode_hello_payload(p, plen, &out_pkt->hello)) {
            set_err(err_buf, err_cap, "Invalid HELLO packet payload.");
            return false;
        }
        return true;
    case SB_NET_PKT_INPUT: {
        if (plen < 11u) {
            set_err(err_buf, err_cap, "Truncated INPUT packet payload.");
            return false;
        }
        uint8_t seat = p[0];
        uint32_t latest = read_u32_le(p + 1);
        uint32_t ack = read_u32_le(p + 5);
        uint8_t cnt = p[9];
        if (seat >= SKYBURNER_NETPLAY_MAX_PLAYERS ||
            cnt == 0u || cnt > SKYBURNER_NETPLAY_INPUT_REDUNDANCY ||
            plen != (uint16_t)(10u + cnt) ||
            (uint32_t)cnt > latest + 1u) {
            set_err(err_buf, err_cap, "Malformed INPUT packet fields.");
            return false;
        }
        out_pkt->input.seat = seat;
        out_pkt->input.latest_frame = latest;
        out_pkt->input.ack_frame = ack;
        out_pkt->input.count = cnt;
        for (uint8_t i = 0; i < cnt; ++i) {
            out_pkt->input.buttons[i] = p[10u + i];
        }
        return true;
    }
    case SB_NET_PKT_SYNC_CHECK:
        if (plen != 20u) {
            set_err(err_buf, err_cap, "Invalid SYNC_CHECK packet size.");
            return false;
        }
        out_pkt->sync_check.frame = read_u32_le(p + 0);
        out_pkt->sync_check.state_digest = read_u64_le(p + 4);
        out_pkt->sync_check.fb_crc32 = read_u32_le(p + 12);
        out_pkt->sync_check.cheats_hash = read_u32_le(p + 16);
        return true;
    case SB_NET_PKT_DISCONNECT:
        if (plen != 64u) {
            set_err(err_buf, err_cap, "Invalid DISCONNECT packet size.");
            return false;
        }
        memcpy(out_pkt->disconnect.reason, p, 64);
        out_pkt->disconnect.reason[63] = '\0';
        return true;
    default:
        set_err(err_buf, err_cap, "Unknown netplay packet type.");
        return false;
    }
}

bool netplay_init(SkyburnerNetSession *s, const SkyburnerNetHandshake *local_hs,
                  uint32_t sync_interval, bool trace_enabled, char *err_buf, size_t err_cap) {
    if (!s || !local_hs) {
        set_err(err_buf, err_cap, "Invalid netplay_init arguments.");
        return false;
    }
    netplay_shutdown(s);

    if (local_hs->local_seat >= SKYBURNER_NETPLAY_MAX_PLAYERS ||
        local_hs->input_delay > SKYBURNER_NETPLAY_MAX_DELAY ||
        local_hs->max_rollback < 1u || local_hs->max_rollback > SKYBURNER_NETPLAY_MAX_ROLLBACK) {
        set_err(err_buf, err_cap, "Invalid local handshake parameters.");
        return false;
    }

    size_t slot_sz = savestate_serialized_size();
    size_t slots = (size_t)local_hs->max_rollback + 4u;
    if (slot_sz == 0 || slots > SIZE_MAX / slot_sz) {
        set_err(err_buf, err_cap, "Snapshot allocation size overflow.");
        return false;
    }

    s->snap_buffer = (uint8_t *)calloc(slots, slot_sz);
    s->snap_frames = (uint32_t *)calloc(slots, sizeof(uint32_t));
    s->snap_valid = (bool *)calloc(slots, sizeof(bool));
    if (!s->snap_buffer || !s->snap_frames || !s->snap_valid) {
        netplay_shutdown(s);
        set_err(err_buf, err_cap, "Out of memory allocating rollback snapshot ring.");
        return false;
    }

    s->snap_slot_size = slot_sz;
    s->snap_slots = slots;
    s->local_hs = *local_hs;
    s->trace_enabled = trace_enabled;
    s->sync_interval = sync_interval ? sync_interval : 30u;
    s->state = SB_NET_STATE_HANDSHAKE;

    /* Delay frames 0..input_delay-1 for the local seat are deterministically idle. */
    uint8_t lseat = s->local_hs.local_seat;
    for (uint32_t d = 0; d < s->local_hs.input_delay; ++d) {
        size_t idx = d % SKYBURNER_NETPLAY_HISTORY_SIZE;
        s->inputs[lseat][idx].frame = d;
        s->inputs[lseat][idx].buttons = 0u;
        s->inputs[lseat][idx].valid = true;
        s->has_local_latest = true;
        s->local_latest_frame = d;
    }
    return true;
}

void netplay_shutdown(SkyburnerNetSession *s) {
    if (!s) return;
    free(s->snap_buffer);
    free(s->snap_frames);
    free(s->snap_valid);
    memset(s, 0, sizeof(*s));
    s->state = SB_NET_STATE_OFFLINE;
}

bool netplay_create_hello_packet(SkyburnerNetSession *s, SkyburnerNetPacket *out_pkt) {
    if (!s || !out_pkt || s->state != SB_NET_STATE_HANDSHAKE) return false;
    memset(out_pkt, 0, sizeof(*out_pkt));
    out_pkt->type = SB_NET_PKT_HELLO;
    out_pkt->hello = s->local_hs;
    s->stats.packets_sent++;
    return true;
}

bool netplay_handle_hello(SkyburnerNetSession *s, const SkyburnerNetPacket *hello_pkt,
                          SkyburnerNetPacket *out_ack_pkt, char *err_buf, size_t err_cap) {
    if (!s || !hello_pkt || !out_ack_pkt ||
        s->state != SB_NET_STATE_HANDSHAKE || hello_pkt->type != SB_NET_PKT_HELLO) {
        set_err(err_buf, err_cap, "Invalid state or packet type for HELLO.");
        return false;
    }
    if (!netplay_validate_handshake(&s->local_hs, &hello_pkt->hello, err_buf, err_cap)) {
        s->stats.packets_rejected++;
        s->state = SB_NET_STATE_ERROR;
        return false;
    }
    s->remote_hs = hello_pkt->hello;
    s->stats.packets_received++;
    s->state = SB_NET_STATE_RUNNING;

    memset(out_ack_pkt, 0, sizeof(*out_ack_pkt));
    out_ack_pkt->type = SB_NET_PKT_HELLO_ACK;
    out_ack_pkt->hello = s->local_hs;
    s->stats.packets_sent++;
    return true;
}

bool netplay_handle_hello_ack(SkyburnerNetSession *s, const SkyburnerNetPacket *ack_pkt,
                              char *err_buf, size_t err_cap) {
    if (!s || !ack_pkt ||
        s->state != SB_NET_STATE_HANDSHAKE || ack_pkt->type != SB_NET_PKT_HELLO_ACK) {
        set_err(err_buf, err_cap, "Invalid state or packet type for HELLO_ACK.");
        return false;
    }
    if (!netplay_validate_handshake(&s->local_hs, &ack_pkt->hello, err_buf, err_cap)) {
        s->stats.packets_rejected++;
        s->state = SB_NET_STATE_ERROR;
        return false;
    }
    s->remote_hs = ack_pkt->hello;
    s->stats.packets_received++;
    s->state = SB_NET_STATE_RUNNING;
    return true;
}

bool netplay_can_advance(const SkyburnerNetSession *s) {
    if (!s || s->state != SB_NET_STATE_RUNNING) return false;
    if (s->current_frame < s->confirmed_frame) return true;
    return (s->current_frame - s->confirmed_frame) < (uint32_t)s->local_hs.max_rollback;
}

static bool has_confirmed_input(const SkyburnerNetSession *s, uint8_t seat, uint32_t frame, uint8_t *out_btn) {
    const SkyburnerNetInputSlot *slot = &s->inputs[seat][frame % SKYBURNER_NETPLAY_HISTORY_SIZE];
    if (slot->valid && slot->frame == frame) {
        if (out_btn) *out_btn = slot->buttons;
        return true;
    }
    return false;
}

static uint8_t resolve_input_causal(const SkyburnerNetSession *s, uint8_t seat, uint32_t frame) {
    uint8_t btn = 0;
    if (has_confirmed_input(s, seat, frame, &btn)) {
        return btn;
    }
    uint32_t lookback = frame < SKYBURNER_NETPLAY_HISTORY_SIZE ? frame : (SKYBURNER_NETPLAY_HISTORY_SIZE - 1u);
    for (uint32_t d = 1u; d <= lookback; ++d) {
        uint32_t prev = frame - d;
        if (has_confirmed_input(s, seat, prev, &btn)) {
            return btn;
        }
    }
    return 0u;
}

static bool save_snapshot_at(SkyburnerNetSession *s, uint32_t frame) {
    size_t idx = (size_t)(frame % s->snap_slots);
    size_t written = 0;
    if (!savestate_save_buffer(s->snap_buffer + idx * s->snap_slot_size, s->snap_slot_size, &written) ||
        written != s->snap_slot_size) {
        return false;
    }
    s->snap_frames[idx] = frame;
    s->snap_valid[idx] = true;
    return true;
}

static void record_digest_at(SkyburnerNetSession *s, uint32_t frame_after_step) {
    SkyburnerNetDigestSlot *d = &s->digests[frame_after_step % SKYBURNER_NETPLAY_HISTORY_SIZE];
    d->frame = frame_after_step;
    d->digest = machine_state_digest();
    d->fb_crc32 = machine_framebuffer_crc32();
    d->valid = true;
}

static bool step_deterministic_frame(SkyburnerNetSession *s, uint32_t frame,
                                     bool save_snap, char *err_buf, size_t err_cap) {
    if (save_snap && !save_snapshot_at(s, frame)) {
        set_err(err_buf, err_cap, "Failed to capture rollback snapshot.");
        s->state = SB_NET_STATE_ERROR;
        return false;
    }

    uint8_t b0 = resolve_input_causal(s, 0u, frame);
    uint8_t b1 = resolve_input_causal(s, 1u, frame);

    size_t idx = frame % SKYBURNER_NETPLAY_HISTORY_SIZE;
    s->used[0][idx].frame = frame;
    s->used[0][idx].buttons = b0;
    s->used[0][idx].valid = true;
    s->used[1][idx].frame = frame;
    s->used[1][idx].buttons = b1;
    s->used[1][idx].valid = true;

    controller_set_connected(&g_sb.input, 0, true);
    controller_set_connected(&g_sb.input, 1, true);
    controller_set_buttons(&g_sb.input, 0, b0);
    controller_set_buttons(&g_sb.input, 1, b1);

    if (!machine_step_frame(250000u)) {
        set_err(err_buf, err_cap, "Machine jammed or timed out during netplay step.");
        s->state = SB_NET_STATE_ERROR;
        return false;
    }

    record_digest_at(s, frame + 1u);
    return true;
}

static bool apply_pending_rollback(SkyburnerNetSession *s, char *err_buf, size_t err_cap) {
    if (!s->rollback_needed) return true;
    if (s->rollback_target >= s->current_frame) {
        s->rollback_needed = false;
        return true;
    }

    uint32_t target = s->rollback_target;
    uint32_t orig_current = s->current_frame;
    size_t idx = (size_t)(target % s->snap_slots);
    if (target < s->confirmed_frame || !s->snap_valid[idx] || s->snap_frames[idx] != target) {
        set_err(err_buf, err_cap, "Missing valid rollback snapshot for target frame.");
        s->state = SB_NET_STATE_ERROR;
        return false;
    }

    if (!savestate_load_buffer(s->snap_buffer + idx * s->snap_slot_size, s->snap_slot_size, err_buf, err_cap)) {
        s->state = SB_NET_STATE_ERROR;
        return false;
    }

    s->rollback_needed = false;
    uint32_t depth = orig_current - target;
    s->stats.rollbacks_total++;
    if (depth > s->stats.max_rollback_depth) {
        s->stats.max_rollback_depth = depth;
    }

    for (uint32_t f = target; f < orig_current; ++f) {
        if (!step_deterministic_frame(s, f, f > target, err_buf, err_cap)) {
            return false;
        }
        s->stats.resim_frames_total++;
    }
    return true;
}

static bool check_sync_match(SkyburnerNetSession *s, uint32_t frame, uint64_t remote_digest,
                             uint32_t remote_fb_crc32, uint32_t remote_cheats_hash,
                             char *err_buf, size_t err_cap) {
    if (remote_cheats_hash != s->local_hs.cheats_hash) {
        s->state = SB_NET_STATE_DESYNCED;
        s->desync.detected = true;
        s->desync.frame = frame;
        s->desync.local_cheats_hash = s->local_hs.cheats_hash;
        s->desync.remote_cheats_hash = remote_cheats_hash;
        snprintf(s->desync.reason, sizeof(s->desync.reason),
                 "Cheats hash mismatch at frame %u (local=0x%08X remote=0x%08X)",
                 frame, s->local_hs.cheats_hash, remote_cheats_hash);
        set_err(err_buf, err_cap, s->desync.reason);
        return false;
    }

    const SkyburnerNetDigestSlot *d = &s->digests[frame % SKYBURNER_NETPLAY_HISTORY_SIZE];
    if (!d->valid || d->frame != frame) {
        s->state = SB_NET_STATE_DESYNCED;
        s->desync.detected = true;
        s->desync.frame = frame;
        snprintf(s->desync.reason, sizeof(s->desync.reason),
                 "Missing local digest history at confirmed frame %u", frame);
        set_err(err_buf, err_cap, s->desync.reason);
        return false;
    }

    if (d->digest != remote_digest || d->fb_crc32 != remote_fb_crc32) {
        s->state = SB_NET_STATE_DESYNCED;
        s->desync.detected = true;
        s->desync.frame = frame;
        s->desync.local_digest = d->digest;
        s->desync.remote_digest = remote_digest;
        s->desync.local_fb_crc32 = d->fb_crc32;
        s->desync.remote_fb_crc32 = remote_fb_crc32;
        s->desync.local_cheats_hash = s->local_hs.cheats_hash;
        s->desync.remote_cheats_hash = remote_cheats_hash;
        snprintf(s->desync.reason, sizeof(s->desync.reason),
                 "State desync at frame %u (local=0x%016llX fb=0x%08X, remote=0x%016llX fb=0x%08X)",
                 frame,
                 (unsigned long long)d->digest, d->fb_crc32,
                 (unsigned long long)remote_digest, remote_fb_crc32);
        set_err(err_buf, err_cap, s->desync.reason);
        return false;
    }

    s->stats.sync_checks_passed++;
    return true;
}

static bool advance_confirmed_and_verify_sync(SkyburnerNetSession *s,
                                              SkyburnerNetPacket *out_sync_pkt,
                                              bool *out_has_sync_pkt,
                                              char *err_buf, size_t err_cap) {
    if (out_has_sync_pkt) *out_has_sync_pkt = false;
    if (s->rollback_needed) return true;

    while (s->confirmed_frame < s->current_frame) {
        uint32_t f = s->confirmed_frame;
        if (!has_confirmed_input(s, 0u, f, NULL) || !has_confirmed_input(s, 1u, f, NULL)) {
            break;
        }
        s->confirmed_frame++;
    }
    s->stats.confirmed_frame = s->confirmed_frame;

    for (size_t i = 0; i < SKYBURNER_NETPLAY_MAX_PENDING_SYNC; ++i) {
        SkyburnerNetSyncEntry *e = &s->pending_sync[i];
        if (e->valid && e->frame <= s->confirmed_frame) {
            e->valid = false;
            if (!check_sync_match(s, e->frame, e->state_digest, e->fb_crc32, e->cheats_hash,
                                  err_buf, err_cap)) {
                return false;
            }
        }
    }

    if (out_sync_pkt && out_has_sync_pkt &&
        s->sync_interval > 0u &&
        s->confirmed_frame >= s->last_sync_sent_frame + s->sync_interval) {
        uint32_t sync_f = s->last_sync_sent_frame + s->sync_interval;
        const SkyburnerNetDigestSlot *d = &s->digests[sync_f % SKYBURNER_NETPLAY_HISTORY_SIZE];
        if (d->valid && d->frame == sync_f) {
            s->last_sync_sent_frame = sync_f;
            memset(out_sync_pkt, 0, sizeof(*out_sync_pkt));
            out_sync_pkt->type = SB_NET_PKT_SYNC_CHECK;
            out_sync_pkt->sync_check.frame = sync_f;
            out_sync_pkt->sync_check.state_digest = d->digest;
            out_sync_pkt->sync_check.fb_crc32 = d->fb_crc32;
            out_sync_pkt->sync_check.cheats_hash = s->local_hs.cheats_hash;
            s->stats.sync_checks_sent++;
            s->stats.packets_sent++;
            *out_has_sync_pkt = true;
        }
    }
    return true;
}

static bool build_redundant_input_pkt(SkyburnerNetSession *s, uint32_t latest_frame,
                                      SkyburnerNetPacket *out_pkt) {
    if (!s->has_local_latest) return false;
    uint8_t lseat = s->local_hs.local_seat;
    uint32_t avail = latest_frame + 1u;
    uint8_t cnt = (uint8_t)(avail > SKYBURNER_NETPLAY_INPUT_REDUNDANCY
                            ? SKYBURNER_NETPLAY_INPUT_REDUNDANCY : avail);
    uint32_t start = latest_frame + 1u - (uint32_t)cnt;

    memset(out_pkt, 0, sizeof(*out_pkt));
    out_pkt->type = SB_NET_PKT_INPUT;
    out_pkt->input.seat = lseat;
    out_pkt->input.latest_frame = latest_frame;
    out_pkt->input.ack_frame = s->confirmed_frame;
    out_pkt->input.count = cnt;
    for (uint8_t i = 0; i < cnt; ++i) {
        uint8_t btn = 0u;
        has_confirmed_input(s, lseat, start + (uint32_t)i, &btn);
        out_pkt->input.buttons[i] = btn;
    }
    s->stats.packets_sent++;
    return true;
}

bool netplay_receive_packet(SkyburnerNetSession *s, const SkyburnerNetPacket *pkt,
                            char *err_buf, size_t err_cap) {
    if (!s || !pkt) {
        set_err(err_buf, err_cap, "Invalid netplay_receive_packet arguments.");
        return false;
    }
    if (s->state != SB_NET_STATE_RUNNING) {
        s->stats.packets_rejected++;
        set_err(err_buf, err_cap, "Netplay session is not running.");
        return false;
    }

    if (pkt->type == SB_NET_PKT_DISCONNECT) {
        s->stats.packets_received++;
        s->state = SB_NET_STATE_DISCONNECTED;
        return true;
    }

    if (pkt->type == SB_NET_PKT_INPUT) {
        uint8_t rseat = pkt->input.seat;
        if (rseat >= SKYBURNER_NETPLAY_MAX_PLAYERS || rseat == s->local_hs.local_seat ||
            pkt->input.count == 0u || pkt->input.count > SKYBURNER_NETPLAY_INPUT_REDUNDANCY ||
            (uint32_t)pkt->input.count > pkt->input.latest_frame + 1u) {
            s->stats.packets_rejected++;
            set_err(err_buf, err_cap, "Rejected malformed or invalid-seat INPUT packet.");
            return false;
        }
        s->stats.packets_received++;
        if (!s->has_remote_latest || pkt->input.latest_frame > s->remote_latest_frame) {
            s->has_remote_latest = true;
            s->remote_latest_frame = pkt->input.latest_frame;
        }
        if (pkt->input.ack_frame > s->remote_ack_frame) {
            s->remote_ack_frame = pkt->input.ack_frame;
        }

        uint32_t start = pkt->input.latest_frame + 1u - (uint32_t)pkt->input.count;
        for (uint8_t i = 0; i < pkt->input.count; ++i) {
            uint32_t f = start + (uint32_t)i;
            uint8_t btn = pkt->input.buttons[i];

            if (f < s->confirmed_frame) {
                continue;
            }
            if (f >= s->confirmed_frame + SKYBURNER_NETPLAY_HISTORY_SIZE) {
                continue;
            }

            SkyburnerNetInputSlot *slot = &s->inputs[rseat][f % SKYBURNER_NETPLAY_HISTORY_SIZE];
            if (!slot->valid || slot->frame != f) {
                slot->frame = f;
                slot->buttons = btn;
                slot->valid = true;

                const SkyburnerNetInputSlot *used = &s->used[rseat][f % SKYBURNER_NETPLAY_HISTORY_SIZE];
                if (f < s->current_frame && used->valid && used->frame == f && used->buttons != btn) {
                    if (!s->rollback_needed || f < s->rollback_target) {
                        s->rollback_needed = true;
                        s->rollback_target = f;
                    }
                }
            }
        }
        return true;
    }

    if (pkt->type == SB_NET_PKT_SYNC_CHECK) {
        s->stats.packets_received++;
        uint32_t f = pkt->sync_check.frame;
        if (!s->rollback_needed && f <= s->confirmed_frame) {
            return check_sync_match(s, f, pkt->sync_check.state_digest, pkt->sync_check.fb_crc32,
                                    pkt->sync_check.cheats_hash, err_buf, err_cap);
        }
        for (size_t i = 0; i < SKYBURNER_NETPLAY_MAX_PENDING_SYNC; ++i) {
            if (!s->pending_sync[i].valid) {
                s->pending_sync[i].frame = f;
                s->pending_sync[i].state_digest = pkt->sync_check.state_digest;
                s->pending_sync[i].fb_crc32 = pkt->sync_check.fb_crc32;
                s->pending_sync[i].cheats_hash = pkt->sync_check.cheats_hash;
                s->pending_sync[i].valid = true;
                return true;
            }
        }
        s->stats.packets_rejected++;
        set_err(err_buf, err_cap, "Pending remote SYNC_CHECK queue overflow.");
        return false;
    }

    s->stats.packets_rejected++;
    set_err(err_buf, err_cap, "Unexpected packet type during RUNNING state.");
    return false;
}

bool netplay_tick_frame(SkyburnerNetSession *s, uint8_t local_buttons,
                        bool *out_advanced,
                        SkyburnerNetPacket *out_input_pkt, bool *out_has_input_pkt,
                        SkyburnerNetPacket *out_sync_pkt, bool *out_has_sync_pkt,
                        char *err_buf, size_t err_cap) {
    if (out_advanced) *out_advanced = false;
    if (out_has_input_pkt) *out_has_input_pkt = false;
    if (out_has_sync_pkt) *out_has_sync_pkt = false;

    if (!s || s->state != SB_NET_STATE_RUNNING) {
        set_err(err_buf, err_cap, "Netplay session must be RUNNING to tick.");
        return false;
    }

    if (!apply_pending_rollback(s, err_buf, err_cap)) {
        return false;
    }
    if (!advance_confirmed_and_verify_sync(s, out_sync_pkt, out_has_sync_pkt, err_buf, err_cap)) {
        return false;
    }

    if (!netplay_can_advance(s)) {
        s->stats.stalls_total++;
        if (out_input_pkt && out_has_input_pkt && s->has_local_latest) {
            *out_has_input_pkt = build_redundant_input_pkt(s, s->local_latest_frame, out_input_pkt);
        }
        return true;
    }

    uint32_t f = s->current_frame;
    if (f == 0u) {
        record_digest_at(s, 0u);
    }

    uint8_t lseat = s->local_hs.local_seat;
    uint32_t target_f = f + (uint32_t)s->local_hs.input_delay;
    SkyburnerNetInputSlot *lslot = &s->inputs[lseat][target_f % SKYBURNER_NETPLAY_HISTORY_SIZE];
    lslot->frame = target_f;
    lslot->buttons = local_buttons;
    lslot->valid = true;
    s->has_local_latest = true;
    s->local_latest_frame = target_f;

    if (out_input_pkt && out_has_input_pkt) {
        *out_has_input_pkt = build_redundant_input_pkt(s, target_f, out_input_pkt);
    }

    if (!step_deterministic_frame(s, f, true, err_buf, err_cap)) {
        return false;
    }
    s->current_frame++;
    s->stats.frames_simulated = s->current_frame;

    SkyburnerNetPacket sync_tmp;
    bool has_sync_tmp = false;
    if (!advance_confirmed_and_verify_sync(s,
                                           (out_sync_pkt && !(*out_has_sync_pkt)) ? &sync_tmp : NULL,
                                           &has_sync_tmp,
                                           err_buf, err_cap)) {
        return false;
    }
    if (has_sync_tmp && out_sync_pkt && out_has_sync_pkt) {
        *out_sync_pkt = sync_tmp;
        *out_has_sync_pkt = true;
    }

    if (out_advanced) *out_advanced = true;
    return true;
}

bool netplay_flush_rollback_and_sync(SkyburnerNetSession *s,
                                     SkyburnerNetPacket *out_sync_pkt, bool *out_has_sync_pkt,
                                     char *err_buf, size_t err_cap) {
    if (out_has_sync_pkt) *out_has_sync_pkt = false;
    if (!s || s->state != SB_NET_STATE_RUNNING) return false;
    if (!apply_pending_rollback(s, err_buf, err_cap)) return false;
    return advance_confirmed_and_verify_sync(s, out_sync_pkt, out_has_sync_pkt, err_buf, err_cap);
}

bool netplay_disconnect(SkyburnerNetSession *s, const char *reason, SkyburnerNetPacket *out_pkt) {
    if (!s) return false;
    s->state = SB_NET_STATE_DISCONNECTED;
    if (out_pkt) {
        memset(out_pkt, 0, sizeof(*out_pkt));
        out_pkt->type = SB_NET_PKT_DISCONNECT;
        snprintf(out_pkt->disconnect.reason, sizeof(out_pkt->disconnect.reason), "%s",
                 (reason && reason[0]) ? reason : "Normal disconnect");
        s->stats.packets_sent++;
    }
    return true;
}

/* ---------------- Deterministic Virtual 2-Peer Wire Harness ---------------- */

#define SELFTEST_QUEUE_CAP 256u

typedef struct {
    bool active;
    uint8_t dest_peer;
    uint32_t deliver_tick;
    size_t len;
    uint8_t raw[SKYBURNER_NETPLAY_MAX_PACKET];
} WirePacketItem;

static uint8_t script_p1_at_tick(uint32_t t) {
    if (t >= 30u && t <= 33u)   return NES_BTN_START;
    if (t >= 70u && t <= 73u)   return NES_BTN_START;
    if (t >= 110u && t <= 113u) return NES_BTN_START;
    if (t >= 130u && t <= 179u) return NES_BTN_RIGHT | NES_BTN_A;
    if (t >= 180u && t <= 239u) return NES_BTN_LEFT | NES_BTN_B;
    return 0u;
}

static uint8_t script_p2_at_tick(uint32_t t) {
    if (t >= 40u && t <= 59u)   return NES_BTN_UP | NES_BTN_A;
    if (t >= 90u && t <= 119u)  return NES_BTN_DOWN | NES_BTN_B;
    if (t >= 150u && t <= 189u) return NES_BTN_LEFT | NES_BTN_START;
    if (t >= 190u && t <= 239u) return NES_BTN_RIGHT | NES_BTN_B;
    return 0u;
}

static bool enqueue_wire(WirePacketItem *q, uint32_t *seq, uint32_t *dropped,
                         uint8_t sender, uint32_t tick, bool allow_drop,
                         const SkyburnerNetPacket *pkt) {
    uint8_t raw[SKYBURNER_NETPLAY_MAX_PACKET];
    size_t len = 0;
    if (!netplay_packet_encode(pkt, raw, sizeof(raw), &len)) return false;

    uint32_t s = (*seq)++;
    /* Drop ~14% of INPUT packets mid-stream so 8-frame redundancy proves self-healing. */
    if (allow_drop && pkt->type == SB_NET_PKT_INPUT && (s % 7u) == 2u) {
        (*dropped)++;
        return true;
    }

    uint32_t latency = 2u + ((s * 3u + sender) % 4u); /* 2..5 ticks asymmetric jitter */
    for (size_t i = 0; i < SELFTEST_QUEUE_CAP; ++i) {
        if (!q[i].active) {
            q[i].active = true;
            q[i].dest_peer = (uint8_t)(1u - sender);
            q[i].deliver_tick = tick + latency;
            q[i].len = len;
            memcpy(q[i].raw, raw, len);
            return true;
        }
    }
    return false;
}

bool netplay_run_selftest(uint32_t frames, bool inject_desync,
                          SkyburnerNetSelfTestResult *out_res,
                          char *err_buf, size_t err_cap) {
    if (!out_res || frames == 0u || !g_sb.rom.prg) {
        set_err(err_buf, err_cap, "netplay_run_selftest requires a loaded ROM and frames > 0.");
        return false;
    }
    memset(out_res, 0, sizeof(*out_res));
    out_res->frames = frames;

    const uint8_t delay = 2u;
    const uint8_t max_rb = 16u;
    const uint32_t sync_iv = 30u;
    const bool socd = g_sb.input.socd_neutral;

    /* 1. Compute offline deterministic reference over exact delayed timeline. */
    machine_reset(socd, false);
    for (uint32_t f = 0; f < frames; ++f) {
        uint8_t p1 = (f < delay) ? 0u : script_p1_at_tick(f - delay);
        uint8_t p2 = (f < delay) ? 0u : script_p2_at_tick(f - delay);
        controller_set_connected(&g_sb.input, 0, true);
        controller_set_connected(&g_sb.input, 1, true);
        controller_set_buttons(&g_sb.input, 0, p1);
        controller_set_buttons(&g_sb.input, 1, p2);
        if (!machine_step_frame(250000u)) {
            set_err(err_buf, err_cap, "Offline reference stepped into jam/timeout.");
            return false;
        }
    }
    out_res->ref_digest = machine_state_digest();
    out_res->ref_fb_crc32 = machine_framebuffer_crc32();

    /* 2. Initialize Peer 0 and Peer 1 independently with matching handshakes. */
    size_t st_sz = savestate_serialized_size();
    uint8_t *p0_state = (uint8_t *)malloc(st_sz);
    uint8_t *p1_state = (uint8_t *)malloc(st_sz);
    WirePacketItem *queue = (WirePacketItem *)calloc(SELFTEST_QUEUE_CAP, sizeof(WirePacketItem));
    if (!p0_state || !p1_state || !queue) {
        free(p0_state);
        free(p1_state);
        free(queue);
        set_err(err_buf, err_cap, "Out of memory allocating selftest buffers.");
        return false;
    }

    SkyburnerNetHandshake hs0, hs1;
    netplay_build_local_handshake(0u, delay, max_rb, 0u, &hs0);
    netplay_build_local_handshake(1u, delay, max_rb, 0u, &hs1);

    SkyburnerNetSession s0 = {0}, s1 = {0};
    if (!netplay_init(&s0, &hs0, sync_iv, false, err_buf, err_cap) ||
        !netplay_init(&s1, &hs1, sync_iv, false, err_buf, err_cap)) {
        netplay_shutdown(&s0);
        netplay_shutdown(&s1);
        free(p0_state);
        free(p1_state);
        free(queue);
        return false;
    }

    /* Wire-encode HELLO and HELLO_ACK handshake */
    SkyburnerNetPacket pkt_a = {0}, pkt_b = {0};
    uint8_t wire[SKYBURNER_NETPLAY_MAX_PACKET];
    size_t wlen = 0;
    bool hs_ok = netplay_create_hello_packet(&s0, &pkt_a) &&
                 netplay_packet_encode(&pkt_a, wire, sizeof(wire), &wlen) &&
                 netplay_packet_decode(wire, wlen, &pkt_b, err_buf, err_cap) &&
                 netplay_handle_hello(&s1, &pkt_b, &pkt_a, err_buf, err_cap) &&
                 netplay_packet_encode(&pkt_a, wire, sizeof(wire), &wlen) &&
                 netplay_packet_decode(wire, wlen, &pkt_b, err_buf, err_cap) &&
                 netplay_handle_hello_ack(&s0, &pkt_b, err_buf, err_cap);
    if (!hs_ok) {
        netplay_shutdown(&s0);
        netplay_shutdown(&s1);
        free(p0_state);
        free(p1_state);
        free(queue);
        return false;
    }

    machine_reset(socd, false);
    size_t written = 0;
    savestate_save_buffer(p0_state, st_sz, &written);
    memcpy(p1_state, p0_state, st_sz);

    uint32_t t0 = 0, t1 = 0;
    uint32_t wire_seq = 0, dropped = 0;
    bool desync_injected = false;
    bool ok = true;
    uint32_t max_ticks = frames * 4u + 200u;

    for (uint32_t tick = 0; tick < max_ticks; ++tick) {
        /* Deliver packets scheduled for this tick */
        for (size_t i = 0; i < SELFTEST_QUEUE_CAP; ++i) {
            if (!queue[i].active || queue[i].deliver_tick > tick) continue;
            queue[i].active = false;
            SkyburnerNetPacket rpkt;
            if (!netplay_packet_decode(queue[i].raw, queue[i].len, &rpkt, err_buf, err_cap)) {
                ok = false;
                break;
            }
            SkyburnerNetSession *target_s = (queue[i].dest_peer == 0u) ? &s0 : &s1;
            if (!netplay_receive_packet(target_s, &rpkt, err_buf, err_cap)) {
                ok = false;
                break;
            }
        }
        if (!ok) break;

        /* Advance or flush Peer 0 */
        if (!savestate_load_buffer(p0_state, st_sz, err_buf, err_cap)) { ok = false; break; }
        SkyburnerNetPacket in_pkt = {0}, sync_pkt = {0};
        bool has_in = false, has_sync = false;
        if (t0 < frames) {
            bool adv = false;
            uint8_t btn = script_p1_at_tick(t0);
            if (!netplay_tick_frame(&s0, btn, &adv, &in_pkt, &has_in, &sync_pkt, &has_sync, err_buf, err_cap)) {
                ok = false;
                break;
            }
            if (adv) t0++;
        } else {
            if (!netplay_flush_rollback_and_sync(&s0, &sync_pkt, &has_sync, err_buf, err_cap)) {
                ok = false;
                break;
            }
            if (s0.confirmed_frame < frames && (tick & 3u) == 0u && s0.has_local_latest) {
                has_in = build_redundant_input_pkt(&s0, s0.local_latest_frame, &in_pkt);
            }
        }
        savestate_save_buffer(p0_state, st_sz, &written);
        if (has_in && !enqueue_wire(queue, &wire_seq, &dropped, 0u, tick, t0 < frames, &in_pkt)) { ok = false; break; }
        if (has_sync && !enqueue_wire(queue, &wire_seq, &dropped, 0u, tick, false, &sync_pkt)) { ok = false; break; }

        /* Advance or flush Peer 1 */
        if (!savestate_load_buffer(p1_state, st_sz, err_buf, err_cap)) { ok = false; break; }
        has_in = false;
        has_sync = false;
        if (t1 < frames) {
            bool adv = false;
            uint8_t btn = script_p2_at_tick(t1);
            if (!netplay_tick_frame(&s1, btn, &adv, &in_pkt, &has_in, &sync_pkt, &has_sync, err_buf, err_cap)) {
                ok = false;
                break;
            }
            if (adv) t1++;
            if (inject_desync && !desync_injected && s1.current_frame >= 60u) {
                g_sb.ram[0x0100u] ^= 0x5Au;
                desync_injected = true;
            }
        } else {
            if (!netplay_flush_rollback_and_sync(&s1, &sync_pkt, &has_sync, err_buf, err_cap)) {
                ok = false;
                break;
            }
            if (s1.confirmed_frame < frames && (tick & 3u) == 0u && s1.has_local_latest) {
                has_in = build_redundant_input_pkt(&s1, s1.local_latest_frame, &in_pkt);
            }
        }
        savestate_save_buffer(p1_state, st_sz, &written);
        if (has_in && !enqueue_wire(queue, &wire_seq, &dropped, 1u, tick, t1 < frames, &in_pkt)) { ok = false; break; }
        if (has_sync && !enqueue_wire(queue, &wire_seq, &dropped, 1u, tick, false, &sync_pkt)) { ok = false; break; }

        if (s0.current_frame == frames && s1.current_frame == frames &&
            s0.confirmed_frame == frames && s1.confirmed_frame == frames) {
            bool any_pending = false;
            for (size_t i = 0; i < SELFTEST_QUEUE_CAP; ++i) {
                if (queue[i].active) { any_pending = true; break; }
            }
            if (!any_pending) break;
        }
    }

    savestate_load_buffer(p0_state, st_sz, NULL, 0);
    out_res->peer0_digest = machine_state_digest();
    out_res->peer0_fb_crc32 = machine_framebuffer_crc32();

    savestate_load_buffer(p1_state, st_sz, NULL, 0);
    out_res->peer1_digest = machine_state_digest();
    out_res->peer1_fb_crc32 = machine_framebuffer_crc32();

    out_res->peer0_rollbacks = s0.stats.rollbacks_total;
    out_res->peer1_rollbacks = s1.stats.rollbacks_total;
    out_res->peer0_max_depth = s0.stats.max_rollback_depth;
    out_res->peer1_max_depth = s1.stats.max_rollback_depth;
    out_res->packets_dropped = dropped;
    out_res->sync_checks_passed = s0.stats.sync_checks_passed + s1.stats.sync_checks_passed;

    if (ok &&
        s0.state == SB_NET_STATE_RUNNING && s1.state == SB_NET_STATE_RUNNING &&
        s0.current_frame == frames && s1.current_frame == frames &&
        s0.confirmed_frame == frames && s1.confirmed_frame == frames &&
        out_res->peer0_digest == out_res->ref_digest &&
        out_res->peer1_digest == out_res->ref_digest &&
        out_res->peer0_fb_crc32 == out_res->ref_fb_crc32 &&
        out_res->peer1_fb_crc32 == out_res->ref_fb_crc32) {
        out_res->converged = true;
    } else if (ok) {
        set_err(err_buf, err_cap, "Netplay peers did not converge to exact reference state.");
        ok = false;
    }

    netplay_shutdown(&s0);
    netplay_shutdown(&s1);
    free(p0_state);
    free(p1_state);
    free(queue);
    return ok;
}
