#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SKYBURNER_NETPLAY_MAGIC            "SBNP"
#define SKYBURNER_NETPLAY_PROTOCOL_VER     1u
#define SKYBURNER_NETPLAY_MAX_PLAYERS      2u
#define SKYBURNER_NETPLAY_MAX_ROLLBACK     16u
#define SKYBURNER_NETPLAY_MAX_DELAY        8u
#define SKYBURNER_NETPLAY_HISTORY_SIZE     64u
#define SKYBURNER_NETPLAY_MAX_PACKET       128u
#define SKYBURNER_NETPLAY_INPUT_REDUNDANCY 8u
#define SKYBURNER_NETPLAY_MAX_PENDING_SYNC 8u

typedef enum {
    SB_NET_STATE_OFFLINE = 0,
    SB_NET_STATE_HANDSHAKE,
    SB_NET_STATE_RUNNING,
    SB_NET_STATE_DESYNCED,
    SB_NET_STATE_DISCONNECTED,
    SB_NET_STATE_ERROR
} SkyburnerNetState;

typedef enum {
    SB_NET_PKT_HELLO = 1,
    SB_NET_PKT_HELLO_ACK = 2,
    SB_NET_PKT_INPUT = 3,
    SB_NET_PKT_SYNC_CHECK = 4,
    SB_NET_PKT_DISCONNECT = 5
} SkyburnerNetPacketType;

typedef struct {
    uint32_t protocol_version;
    uint32_t recomp_prg_hash;
    uint32_t recomp_cart_hash;
    char rom_sha256[65];
    uint32_t rom_prg_crc32;
    uint32_t rom_chr_crc32;
    uint32_t cheats_hash;
    uint8_t gameplay_mode;
    uint8_t player_count;
    uint8_t local_seat;
    uint8_t socd_neutral;
    uint8_t hooks_enabled;
    uint8_t input_delay;
    uint8_t max_rollback;
} SkyburnerNetHandshake;

typedef struct {
    SkyburnerNetPacketType type;
    union {
        SkyburnerNetHandshake hello;
        struct {
            uint8_t seat;
            uint32_t latest_frame;
            uint32_t ack_frame;
            uint8_t count;
            uint8_t buttons[SKYBURNER_NETPLAY_INPUT_REDUNDANCY];
        } input;
        struct {
            uint32_t frame;
            uint64_t state_digest;
            uint32_t fb_crc32;
            uint32_t cheats_hash;
        } sync_check;
        struct {
            char reason[64];
        } disconnect;
    };
} SkyburnerNetPacket;

typedef struct {
    uint32_t frames_simulated;
    uint32_t confirmed_frame;
    uint32_t rollbacks_total;
    uint32_t resim_frames_total;
    uint32_t max_rollback_depth;
    uint32_t stalls_total;
    uint32_t packets_sent;
    uint32_t packets_received;
    uint32_t packets_rejected;
    uint32_t sync_checks_sent;
    uint32_t sync_checks_passed;
} SkyburnerNetStats;

typedef struct {
    bool detected;
    uint32_t frame;
    uint64_t local_digest;
    uint64_t remote_digest;
    uint32_t local_fb_crc32;
    uint32_t remote_fb_crc32;
    uint32_t local_cheats_hash;
    uint32_t remote_cheats_hash;
    char reason[128];
} SkyburnerNetDesyncInfo;

typedef struct {
    uint32_t frame;
    uint8_t buttons;
    bool valid;
} SkyburnerNetInputSlot;

typedef struct {
    uint32_t frame;
    uint64_t digest;
    uint32_t fb_crc32;
    bool valid;
} SkyburnerNetDigestSlot;

typedef struct {
    uint32_t frame;
    uint64_t state_digest;
    uint32_t fb_crc32;
    uint32_t cheats_hash;
    bool valid;
} SkyburnerNetSyncEntry;

typedef struct {
    SkyburnerNetState state;
    SkyburnerNetHandshake local_hs;
    SkyburnerNetHandshake remote_hs;
    bool trace_enabled;
    uint32_t sync_interval;
    uint32_t current_frame;
    uint32_t confirmed_frame;
    uint32_t last_sync_sent_frame;

    bool rollback_needed;
    uint32_t rollback_target;

    uint8_t *snap_buffer;
    size_t snap_slot_size;
    size_t snap_slots;
    uint32_t *snap_frames;
    bool *snap_valid;

    SkyburnerNetInputSlot inputs[SKYBURNER_NETPLAY_MAX_PLAYERS][SKYBURNER_NETPLAY_HISTORY_SIZE];
    SkyburnerNetInputSlot used[SKYBURNER_NETPLAY_MAX_PLAYERS][SKYBURNER_NETPLAY_HISTORY_SIZE];
    SkyburnerNetDigestSlot digests[SKYBURNER_NETPLAY_HISTORY_SIZE];
    SkyburnerNetSyncEntry pending_sync[SKYBURNER_NETPLAY_MAX_PENDING_SYNC];

    bool has_local_latest;
    uint32_t local_latest_frame;
    bool has_remote_latest;
    uint32_t remote_latest_frame;
    uint32_t remote_ack_frame;

    SkyburnerNetStats stats;
    SkyburnerNetDesyncInfo desync;
} SkyburnerNetSession;

typedef struct {
    uint32_t frames;
    uint32_t peer0_rollbacks;
    uint32_t peer1_rollbacks;
    uint32_t peer0_max_depth;
    uint32_t peer1_max_depth;
    uint32_t packets_dropped;
    uint32_t sync_checks_passed;
    uint64_t ref_digest;
    uint64_t peer0_digest;
    uint64_t peer1_digest;
    uint32_t ref_fb_crc32;
    uint32_t peer0_fb_crc32;
    uint32_t peer1_fb_crc32;
    bool converged;
} SkyburnerNetSelfTestResult;

void netplay_build_local_handshake(uint8_t local_seat, uint8_t input_delay, uint8_t max_rollback,
                                   uint8_t gameplay_mode, SkyburnerNetHandshake *out_hs);
bool netplay_validate_handshake(const SkyburnerNetHandshake *local_hs,
                                const SkyburnerNetHandshake *remote_hs,
                                char *err_buf, size_t err_cap);

bool netplay_is_online(const SkyburnerNetSession *s);
bool netplay_allows_savestate(const SkyburnerNetSession *s);
bool netplay_allows_rewind(const SkyburnerNetSession *s);
bool netplay_allows_cheat_mutation(const SkyburnerNetSession *s);
bool netplay_allows_socd_mutation(const SkyburnerNetSession *s);

bool netplay_packet_encode(const SkyburnerNetPacket *pkt, uint8_t *dst, size_t dst_cap, size_t *out_len);
bool netplay_packet_decode(const uint8_t *src, size_t src_len, SkyburnerNetPacket *out_pkt,
                           char *err_buf, size_t err_cap);

bool netplay_init(SkyburnerNetSession *s, const SkyburnerNetHandshake *local_hs,
                  uint32_t sync_interval, bool trace_enabled, char *err_buf, size_t err_cap);
void netplay_shutdown(SkyburnerNetSession *s);

bool netplay_create_hello_packet(SkyburnerNetSession *s, SkyburnerNetPacket *out_pkt);
bool netplay_handle_hello(SkyburnerNetSession *s, const SkyburnerNetPacket *hello_pkt,
                          SkyburnerNetPacket *out_ack_pkt, char *err_buf, size_t err_cap);
bool netplay_handle_hello_ack(SkyburnerNetSession *s, const SkyburnerNetPacket *ack_pkt,
                              char *err_buf, size_t err_cap);

bool netplay_can_advance(const SkyburnerNetSession *s);
bool netplay_receive_packet(SkyburnerNetSession *s, const SkyburnerNetPacket *pkt,
                            char *err_buf, size_t err_cap);
bool netplay_tick_frame(SkyburnerNetSession *s, uint8_t local_buttons,
                        bool *out_advanced,
                        SkyburnerNetPacket *out_input_pkt, bool *out_has_input_pkt,
                        SkyburnerNetPacket *out_sync_pkt, bool *out_has_sync_pkt,
                        char *err_buf, size_t err_cap);
bool netplay_flush_rollback_and_sync(SkyburnerNetSession *s,
                                     SkyburnerNetPacket *out_sync_pkt, bool *out_has_sync_pkt,
                                     char *err_buf, size_t err_cap);
bool netplay_disconnect(SkyburnerNetSession *s, const char *reason, SkyburnerNetPacket *out_pkt);

bool netplay_run_selftest(uint32_t frames, bool inject_desync,
                          SkyburnerNetSelfTestResult *out_res,
                          char *err_buf, size_t err_cap);

#ifdef __cplusplus
}
#endif
