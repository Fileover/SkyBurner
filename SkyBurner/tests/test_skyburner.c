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
#include "replay.h"
#include "rewind.h"
#include "savestate.h"
#include "wide_playfield.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
        g_failures++; \
    } \
} while (0)

static int dummy_bad_hook_cb(uint16_t pc, void *user_ctx) {
    (void)pc;
    (void)user_ctx;
    return 0;
}

static uint8_t read_shifted_byte(ControllerSystem *sys, int port) {
    uint8_t out = 0;
    for (int i = 0; i < 8; ++i) {
        uint8_t b = controller_read_port(sys, port, 0x40u) & 1u;
        out |= (uint8_t)(b << i);
    }
    return out;
}

static void test_rom_identity_guard(const char *rom_dir) {
    char jp_path[512];
    char us_path[512];
    char bad_path[512];
    snprintf(jp_path, sizeof(jp_path), "%s/After Burner (Japan) (En).nes", rom_dir);
    snprintf(us_path, sizeof(us_path), "%s/After Burner (USA) (Unl).nes", rom_dir);
    snprintf(bad_path, sizeof(bad_path), "%s/does_not_exist.nes", rom_dir);

    char err[512];
    SkyburnerRom rom;

    bool ok_jp = skyburner_rom_load(jp_path, false, &rom, err, sizeof(err));
    CHECK(ok_jp, err);
    if (ok_jp) {
        CHECK(rom.verified_japan_rev, "Japan ROM should match verified revision");
        CHECK(rom.mapper == 68u, "Japan ROM mapper must be 68");
        CHECK(rom.prg_size == 131072u, "Japan ROM PRG must be 128 KiB");
        CHECK(rom.chr_size == 262144u, "Japan ROM CHR must be 256 KiB");
        CHECK(rom.prg_crc32 == SKYBURNER_EXPECTED_PRG_CRC32, "PRG CRC32 mismatch");
        skyburner_rom_free(&rom);
    }

    bool ok_us = skyburner_rom_load(us_path, false, &rom, err, sizeof(err));
    CHECK(!ok_us, "USA Unl ROM must be rejected when allow_unverified=false");
    if (ok_us) skyburner_rom_free(&rom);

    bool ok_missing = skyburner_rom_load(bad_path, false, &rom, err, sizeof(err));
    CHECK(!ok_missing, "Missing ROM must fail cleanly");
}

static void test_controller_system(void) {
    ControllerSystem sys;

    controller_init(&sys, false);
    controller_set_buttons(&sys, 0, NES_BTN_LEFT | NES_BTN_RIGHT | NES_BTN_A);
    controller_write_4016(&sys, 1);
    controller_write_4016(&sys, 0);
    uint8_t stock_p1 = read_shifted_byte(&sys, 0);
    CHECK(stock_p1 == (NES_BTN_LEFT | NES_BTN_RIGHT | NES_BTN_A),
          "SOCD OFF must preserve stock raw NES opposing bits");

    controller_init(&sys, true);
    controller_set_buttons(&sys, 0, NES_BTN_LEFT | NES_BTN_RIGHT | NES_BTN_UP | NES_BTN_START);
    controller_write_4016(&sys, 1);
    controller_write_4016(&sys, 0);
    uint8_t filtered_p1 = read_shifted_byte(&sys, 0);
    CHECK(filtered_p1 == (NES_BTN_UP | NES_BTN_START),
          "SOCD ON must cancel L+R while keeping UP+START");

    controller_set_buttons(&sys, 1, NES_BTN_B | NES_BTN_DOWN);
    controller_set_connected(&sys, 1, false);
    controller_write_4016(&sys, 1);
    controller_write_4016(&sys, 0);
    uint8_t disc_p2 = read_shifted_byte(&sys, 1);
    CHECK(disc_p2 == 0u, "Disconnected port must read 0 with no stuck button");
}

typedef struct {
    uint64_t trace_hash;
    uint64_t mem_hash;
    uint64_t state_digest;
    uint64_t total_cycles;
    uint64_t native_dispatches;
    uint64_t interp_steps;
    uint32_t fb_crc32;
    uint64_t apu_samples;
    uint64_t apu_nonzero;
    uint8_t nmi_zp_f9;
} RunSnapshot;

static bool run_scenario(const SkyburnerRom *rom, uint32_t frames, bool enable_hooks,
                         const SkyburnerInputEvent *events, size_t event_count,
                         RunSnapshot *out, SkyburnerGameTelemetry *out_telem) {
    if (!skyburner_game_register_hooks(enable_hooks)) return false;
    if (!machine_init(rom, false, true)) return false;

    machine_miss_log_enable(true);
    bool ok = machine_run_frames(frames, events, event_count, 250000u);
    machine_miss_log_enable(false);

    out->trace_hash = cyc_trace_hash;
    out->mem_hash = machine_current_mem_hash();
    out->state_digest = machine_state_digest();
    out->total_cycles = g_sb.stats.total_cycles;
    out->native_dispatches = g_sb.stats.native_dispatches;
    out->interp_steps = g_sb.stats.interp_steps;
    out->fb_crc32 = machine_framebuffer_crc32();
    out->apu_samples = g_sb.apu.total_samples;
    out->apu_nonzero = g_sb.apu.nonzero_samples;
    out->nmi_zp_f9 = g_sb.ram[0xF9];
    if (out_telem) *out_telem = skyburner_game_telemetry();

    machine_shutdown();
    return ok;
}

static bool framebuffer_has_variation(const uint32_t *fb) {
    uint32_t first = fb[0];
    for (int i = 1; i < NES_PPU_WIDTH * NES_PPU_HEIGHT; ++i) {
        if (fb[i] != first) return true;
    }
    return false;
}

static void test_boot_determinism_ppu_apu_and_hooks(const SkyburnerRom *rom) {
    RunSnapshot stock_a = {0}, stock_b = {0}, hooks_on = {0};
    SkyburnerGameTelemetry t_off = {0}, t_on = {0};

    skyburner_hook_reset_registry();
    CHECK(skyburner_hook_register("skyburner.nonexistent.site", 0x1234u, dummy_bad_hook_cb, NULL),
          "Registration should accept string before validate");
    CHECK(!cyc_hooks_validate(), "cyc_hooks_validate must reject unknown hook site");

    bool ok_a = run_scenario(rom, 180u, false, NULL, 0, &stock_a, &t_off);
    CHECK(ok_a, "180-frame stock boot must complete without jam or hang");
    CHECK(stock_a.native_dispatches >= 150u, "Recompiled native C dispatch must execute");
    CHECK(stock_a.interp_steps < 500u, "Seeded switchable banks must eliminate ROM interpreter loops");
    CHECK(stock_a.trace_hash == 0x1532E946F441C85CULL, "Seeded native code must match pre-seed trace hash");
    CHECK(stock_a.mem_hash == 0x5F871E66F745FE3FULL, "Seeded native code must match validated mem hash");
    CHECK(stock_a.fb_crc32 == 0x7DD215DBu, "Seeded native code must match pre-seed video CRC32");
    CHECK(stock_a.state_digest == 0x7BB9121747BBBD2DULL, "Seeded native code must match validated digest");
    CHECK(stock_a.nmi_zp_f9 >= 150u, "After Burner NMI frame counter $F9 must advance");
    CHECK(stock_a.apu_samples > 100000u, "2A03 APU must produce 48 kHz samples over 180 frames");
    CHECK(stock_a.apu_nonzero > 0u, "After Burner must emit non-silent APU audio by frame 180");
    CHECK(t_off.nmi_hits == 0 && t_off.ctrl_hits == 0, "Disabled hooks must never fire");

    /* Verify zero uncompiled ROM misses during standard 180-frame boot. */
    CHECK(skyburner_game_register_hooks(false), "Hook init for miss/framebuffer check");
    CHECK(machine_init(rom, false, false), "Machine init for miss/framebuffer check");
    machine_miss_log_enable(true);
    CHECK(machine_run_frames(180u, NULL, 0, 250000u), "180-frame run for miss/framebuffer check");
    CHECK(machine_miss_log_count() == 0u, "Seeded 180-frame boot must have 0 ROM instruction misses");
    CHECK(framebuffer_has_variation(machine_framebuffer()), "Rendered 256x240 framebuffer must show visible tiles/sprites");
    machine_miss_log_enable(false);
    machine_shutdown();

    bool ok_b = run_scenario(rom, 180u, false, NULL, 0, &stock_b, &t_off);
    CHECK(ok_b, "Second 180-frame boot must succeed");
    CHECK(stock_a.trace_hash == stock_b.trace_hash, "cyc_trace_hash must be deterministic");
    CHECK(stock_a.mem_hash == stock_b.mem_hash, "cyc_mem_hash must be deterministic");
    CHECK(stock_a.state_digest == stock_b.state_digest, "Full state_digest must be deterministic");
    CHECK(stock_a.fb_crc32 == stock_b.fb_crc32, "Rendered 256x240 framebuffer CRC32 must match identically");
    CHECK(stock_a.apu_samples == stock_b.apu_samples, "APU sample count must match identically");
    CHECK(stock_a.total_cycles == stock_b.total_cycles, "Total CPU cycles must match exactly");

    bool ok_h = run_scenario(rom, 180u, true, NULL, 0, &hooks_on, &t_on);
    CHECK(ok_h, "180-frame run with passive hooks enabled must succeed");
    CHECK(t_on.nmi_hits >= 150u, "Verified NMI hook ($E4B7) must fire on frames");
    CHECK(t_on.ctrl_hits >= 100u, "Verified controller poll hook ($C4D3) must fire on frames");
    CHECK(hooks_on.trace_hash == stock_a.trace_hash, "Passive hooks must preserve stock trace hash");
    CHECK(hooks_on.state_digest == stock_a.state_digest, "Passive hooks must preserve stock state");
    CHECK(hooks_on.fb_crc32 == stock_a.fb_crc32, "Passive hooks must preserve exact video output");
}

static void test_input_vector_gameplay(const SkyburnerRom *rom) {
    SkyburnerInputEvent events[] = {
        { 50u, 55u, NES_BTN_START, 0u },
        { 90u, 95u, NES_BTN_START, 0u },
        { 130u, 135u, NES_BTN_START, 0u },
        { 150u, 190u, NES_BTN_RIGHT | NES_BTN_A, 0u },
        { 191u, 225u, NES_BTN_LEFT | NES_BTN_B, 0u },
    };
    RunSnapshot idle_240 = {0}, play_a = {0}, play_b = {0};

    CHECK(run_scenario(rom, 240u, false, NULL, 0, &idle_240, NULL), "240-frame idle run must succeed");
    CHECK(run_scenario(rom, 240u, false, events, sizeof(events) / sizeof(events[0]), &play_a, NULL),
          "240-frame input-vector run A must succeed without Sprite-0 or loop hang");
    CHECK(run_scenario(rom, 240u, false, events, sizeof(events) / sizeof(events[0]), &play_b, NULL),
          "240-frame input-vector run B must succeed");

    CHECK(play_a.interp_steps < 500u, "Seeded gameplay run must stay overwhelmingly native");
    CHECK(play_a.state_digest != idle_240.state_digest,
          "Pressing Start + flying inputs must change guest state relative to idle");
    CHECK(play_a.fb_crc32 != idle_240.fb_crc32,
          "Pressing Start + flying inputs must change rendered framebuffer relative to idle");
    CHECK(play_a.trace_hash == play_b.trace_hash, "Input-vector trace hash must repeat identically");
    CHECK(play_a.state_digest == play_b.state_digest, "Input-vector state digest must repeat identically");
}

static void test_savestate_transactional_and_roundtrip(const SkyburnerRom *rom) {
    SkyburnerInputEvent events[] = {
        { 50u, 55u, NES_BTN_START, 0u },
        { 90u, 95u, NES_BTN_START, 0u },
        { 120u, 179u, NES_BTN_RIGHT | NES_BTN_A, 0u },
    };
    size_t ev_count = sizeof(events) / sizeof(events[0]);

    /* 1. Continuous 180-frame reference run. */
    RunSnapshot continuous = {0};
    CHECK(run_scenario(rom, 180u, false, events, ev_count, &continuous, NULL),
          "Continuous 180-frame run for savestate reference must succeed");

    /* 2. Run 90 frames, save state, corrupt live RAM/reset, load state, run remaining 90 frames. */
    CHECK(skyburner_game_register_hooks(false), "Hook init for savestate test");
    CHECK(machine_init(rom, false, true), "Machine init for savestate test");
    for (uint32_t f = 0; f < 90u; ++f) {
        skyburner_input_apply_frame(&g_sb.input, events, ev_count, f);
        CHECK(machine_step_frame(250000u), "First half step must succeed");
    }

    size_t sz = savestate_serialized_size();
    uint8_t *buf = (uint8_t *)malloc(sz);
    CHECK(buf != NULL, "Allocate savestate buffer");
    size_t written = 0;
    CHECK(savestate_save_buffer(buf, sz, &written) && written == sz, "Save state at frame 90");

    /* Negative transactional checks: live state after mutation must NOT be damaged by bad loads. */
    machine_reset(false, true);
    uint64_t dirty_digest = machine_state_digest();
    char err[256];

    uint8_t *bad_crc = (uint8_t *)malloc(sz);
    memcpy(bad_crc, buf, sz);
    bad_crc[sz - 1u] ^= 0xFFu;
    CHECK(!savestate_load_buffer(bad_crc, sz, err, sizeof(err)), "Corrupt CRC savestate must be rejected");
    CHECK(machine_state_digest() == dirty_digest, "Failed CRC load must leave live machine intact");
    free(bad_crc);

    CHECK(!savestate_load_buffer(buf, sz - 10u, err, sizeof(err)), "Truncated savestate must be rejected");
    CHECK(machine_state_digest() == dirty_digest, "Failed truncated load must leave live machine intact");

    uint8_t *bad_magic = (uint8_t *)malloc(sz);
    memcpy(bad_magic, buf, sz);
    bad_magic[0] = 'X';
    CHECK(!savestate_load_buffer(bad_magic, sz, err, sizeof(err)), "Bad magic savestate must be rejected");
    free(bad_magic);

    /* SOCD mismatch rejection */
    machine_reset(true, true);
    CHECK(!savestate_load_buffer(buf, sz, err, sizeof(err)), "Mismatched SOCD savestate must be rejected");
    machine_reset(false, true);

    /* Valid restore and continue frames 90..179 */
    CHECK(savestate_load_buffer(buf, sz, err, sizeof(err)), err);
    for (uint32_t f = 90u; f < 180u; ++f) {
        skyburner_input_apply_frame(&g_sb.input, events, ev_count, f);
        CHECK(machine_step_frame(250000u), "Second half step after load must succeed");
    }

    CHECK(cyc_trace_hash == continuous.trace_hash, "Savestate resume trace_hash must match continuous run");
    CHECK(machine_current_mem_hash() == continuous.mem_hash, "Savestate resume mem_hash must match continuous run");
    CHECK(machine_state_digest() == continuous.state_digest, "Savestate resume digest must match continuous run");
    CHECK(machine_framebuffer_crc32() == continuous.fb_crc32, "Savestate resume video CRC32 must match");
    CHECK(g_sb.apu.total_samples == continuous.apu_samples, "Savestate resume APU sample count must match");
    CHECK(g_sb.ram[0xF9] == continuous.nmi_zp_f9, "Savestate resume ZP[$F9] must match");

    free(buf);
    machine_shutdown();
}

static void test_replay_system_and_desync_detection(const SkyburnerRom *rom) {
    SkyburnerInputEvent events[] = {
        { 50u, 55u, NES_BTN_START, 0u },
        { 90u, 95u, NES_BTN_START, 0u },
        { 130u, 179u, NES_BTN_LEFT | NES_BTN_B, 0u },
    };
    size_t ev_count = sizeof(events) / sizeof(events[0]);

    CHECK(skyburner_game_register_hooks(false), "Hook init for replay test");
    CHECK(machine_init(rom, false, true), "Machine init for replay test");

    SkyburnerReplay rec;
    replay_init(&rec, 60u, false, false);
    for (uint32_t f = 0; f < 180u; ++f) {
        skyburner_input_apply_frame(&g_sb.input, events, ev_count, f);
        uint8_t p1 = g_sb.input.seats[0].raw_buttons;
        uint8_t p2 = g_sb.input.seats[1].raw_buttons;
        CHECK(machine_step_frame(250000u), "Replay record step must succeed");
        CHECK(replay_record_frame(&rec, p1, p2, g_sb.stats.frames_executed,
                                  machine_state_digest(), machine_framebuffer_crc32()),
              "Replay record frame");
    }
    CHECK(replay_finalize(&rec, g_sb.stats.frames_executed,
                          machine_state_digest(), machine_framebuffer_crc32()),
          "Replay finalize");
    CHECK(rec.header.frame_count == 180u, "Replay must contain 180 frames");
    CHECK(rec.header.checkpoint_count == 3u, "Replay must contain checkpoints at 60, 120, 180");

    const char *tmp_path = "skyburner_test_tmp.sbr";
    char err[256];
    CHECK(replay_save_file(&rec, tmp_path, err, sizeof(err)), err);
    replay_free(&rec);

    SkyburnerReplay loaded;
    CHECK(replay_load_file(tmp_path, &loaded, err, sizeof(err)), err);
    remove(tmp_path);

    uint32_t desync_frame = 0;
    CHECK(replay_verify_playback(&loaded, true, &desync_frame, err, sizeof(err)), err);
    CHECK(desync_frame == 0u, "Clean replay playback must report 0 desyncs");

    /* Inject checkpoint corruption at frame 120 and confirm desync detection fires on frame 120. */
    loaded.checkpoints[1].state_digest ^= 1ULL;
    CHECK(!replay_verify_playback(&loaded, true, &desync_frame, err, sizeof(err)),
          "Corrupted replay checkpoint must trigger desync error");
    CHECK(desync_frame == 120u, "Desync must pinpoint exact checkpoint frame 120");

    replay_free(&loaded);
    machine_shutdown();
}

static void test_input_config_remapping_and_persistence(void) {
    SkyburnerInputConfig cfg;
    input_config_set_defaults(&cfg);
    CHECK(cfg.version == SKYBURNER_INPUT_CONFIG_VERSION, "Input config version must be 1");
    CHECK(!cfg.socd_neutral, "Default input config must keep SOCD OFF");
    CHECK(cfg.players[0].pad_primary[SB_ACT_A] == PS_BTN_CIRCLE, "P1 A default PlayStation must be Circle");
    CHECK(cfg.players[0].pad_alt[SB_ACT_A] == PS_BTN_R1, "P1 A alt PlayStation must be R1");
    CHECK(cfg.players[0].pad_primary[SB_ACT_B] == PS_BTN_CROSS, "P1 B default PlayStation must be Cross");
    CHECK(cfg.players[0].pad_alt[SB_ACT_B] == PS_BTN_SQUARE, "P1 B alt PlayStation must be Square");
    CHECK(cfg.players[0].pad_primary[SB_ACT_START] == PS_BTN_OPTIONS, "P1 Start PlayStation must be Options");
    CHECK(cfg.players[0].pad_primary[SB_ACT_SELECT] == PS_BTN_SHARE, "P1 Select PlayStation must be Share");
    CHECK(cfg.players[0].pad_primary[SB_ACT_REWIND] == PS_BTN_L2, "P1 Rewind PlayStation must be L2");
    CHECK(strcmp(cfg.players[0].key_primary[SB_ACT_REWIND], "Backspace") == 0,
          "P1 Rewind keyboard default must be Backspace");

    char err[256];
    SkyburnerAction conflict = SB_ACT_COUNT;
    CHECK(!input_config_rebind_key(&cfg, 0, SB_ACT_A, "Escape", true, &conflict, err, sizeof(err)),
          "Reserved host key Escape must be rejected");
    CHECK(!input_config_rebind_key(&cfg, 0, SB_ACT_A, "F6", true, &conflict, err, sizeof(err)),
          "Reserved host key F6 must be rejected");
    CHECK(!input_config_rebind_key(&cfg, 0, SB_ACT_A, "Z", false, &conflict, err, sizeof(err)),
          "Conflicting key without allow_swap must fail");
    CHECK(conflict == SB_ACT_B, "Conflict detection must identify SB_ACT_B");

    /* Swap rebind: A <- Z swaps with B (which gets A's previous 'X') */
    CHECK(input_config_rebind_key(&cfg, 0, SB_ACT_A, "Z", true, &conflict, err, sizeof(err)), err);
    CHECK(conflict == SB_ACT_B, "Swap rebind must report swapped action");
    CHECK(strcmp(cfg.players[0].key_primary[SB_ACT_A], "Z") == 0, "A must now be bound to Z");
    CHECK(strcmp(cfg.players[0].key_primary[SB_ACT_B], "X") == 0, "B must receive swapped X");

    /* PlayStation gamepad swap rebind: Rewind <- R1 swaps with A's alt R1 */
    CHECK(input_config_rebind_pad(&cfg, 0, SB_ACT_REWIND, PS_BTN_R1, true, &conflict, err, sizeof(err)), err);
    CHECK(conflict == SB_ACT_A, "Gamepad swap must report SB_ACT_A");
    CHECK(cfg.players[0].pad_primary[SB_ACT_REWIND] == PS_BTN_R1, "Rewind must be bound to R1");
    CHECK(cfg.players[0].pad_alt[SB_ACT_A] == PS_BTN_L2, "A alt must receive previous Rewind button L2");

    /* Save and reload persistence round-trip */
    cfg.players[0].analog_deadzone = 0.25f;
    cfg.players[0].assigned_gamepad_slot = 1;
    const char *cfg_path = "skyburner_test_controls.cfg";
    CHECK(input_config_save_file(&cfg, cfg_path, err, sizeof(err)), err);

    SkyburnerInputConfig loaded;
    input_config_set_defaults(&loaded);
    CHECK(input_config_load_file(cfg_path, &loaded, err, sizeof(err)), err);
    remove(cfg_path);

    CHECK(strcmp(loaded.players[0].key_primary[SB_ACT_A], "Z") == 0, "Loaded config must keep key A=Z");
    CHECK(strcmp(loaded.players[0].key_primary[SB_ACT_B], "X") == 0, "Loaded config must keep key B=X");
    CHECK(loaded.players[0].pad_primary[SB_ACT_REWIND] == PS_BTN_R1, "Loaded config must keep Rewind=R1");
    CHECK(loaded.players[0].assigned_gamepad_slot == 1, "Loaded config must keep gamepad_slot=1");
    CHECK(loaded.players[0].analog_deadzone > 0.24f && loaded.players[0].analog_deadzone < 0.26f,
          "Loaded config must preserve radial deadzone");

    /* Preset switch + transactional corrupt-config rejection */
    CHECK(input_config_apply_preset(&loaded, "arcade_triggers"), "arcade_triggers preset must succeed");
    CHECK(loaded.players[0].pad_primary[SB_ACT_A] == PS_BTN_R2, "arcade_triggers binds A to R2");
    CHECK(!input_config_apply_preset(&loaded, "nonexistent"), "Unknown preset must fail");

    const char *bad_cfg = "skyburner_test_bad_controls.cfg";
    FILE *fp = fopen(bad_cfg, "w");
    CHECK(fp != NULL, "Create corrupt controls test file");
    if (fp) {
        fprintf(fp, "version=99\n[player1]\n");
        fclose(fp);
    }
    SkyburnerInputConfig untouched = loaded;
    CHECK(!input_config_load_file(bad_cfg, &loaded, err, sizeof(err)),
          "Unsupported config version must be rejected");
    remove(bad_cfg);
    CHECK(loaded.players[0].pad_primary[SB_ACT_A] == untouched.players[0].pad_primary[SB_ACT_A],
          "Failed config load must leave existing config intact");
}

static void test_rewind_ring_buffer_and_determinism(const SkyburnerRom *rom) {
    SkyburnerInputEvent events[] = {
        { 160u, 163u, NES_BTN_START, 0u },
        { 220u, 223u, NES_BTN_START, 0u },
    };
    size_t ev_count = sizeof(events) / sizeof(events[0]);

    cheats_init();
    CHECK(skyburner_game_register_hooks(false), "Hook init for rewind test");
    CHECK(machine_init(rom, false, true), "Machine init for rewind test");

    /* Bounded ring buffer with capacity=120, stride=1: run 180 frames -> wraparound holds frames 61..180 */
    SkyburnerRewind rw;
    CHECK(rewind_init(&rw, 120u, 1u), "Initialize 120-slot rewind ring buffer");
    CHECK(rewind_memory_bytes(&rw) == 120u * savestate_serialized_size(),
          "Rewind memory usage must equal capacity * slot_size");

    uint64_t digest_90 = 0, trace_90 = 0;
    uint32_t fb_90 = 0;
    uint64_t digest_180 = 0, mem_180 = 0, trace_180 = 0;
    uint32_t fb_180 = 0;
    uint64_t apu_180 = 0;

    for (uint32_t f = 0; f < 180u; ++f) {
        skyburner_input_apply_frame(&g_sb.input, events, ev_count, f);
        CHECK(machine_step_frame(250000u), "Rewind forward step must succeed");
        CHECK(rewind_push_current(&rw, false), "Rewind push must succeed");
        if (f == 89u) {
            digest_90 = machine_state_digest();
            trace_90 = cyc_trace_hash;
            fb_90 = machine_framebuffer_crc32();
        }
    }
    digest_180 = machine_state_digest();
    mem_180 = machine_current_mem_hash();
    trace_180 = cyc_trace_hash;
    fb_180 = machine_framebuffer_crc32();
    apu_180 = g_sb.apu.total_samples;

    CHECK(rewind_count(&rw) == 120u, "Wrapped 120-slot ring buffer must hold exactly 120 snapshots");

    /* Rewind 91 pops back to frame 90 (popping frames 180, 179, ..., 90) */
    char err[256];
    for (int pop = 0; pop < 91; ++pop) {
        CHECK(rewind_pop_and_restore(&rw, err, sizeof(err)), err);
    }
    CHECK(g_sb.stats.frames_executed == 90u, "Rewinding 91 slots from 180 must land on frame 90");
    CHECK(machine_state_digest() == digest_90, "Rewound frame 90 state_digest must match exactly");
    CHECK(cyc_trace_hash == trace_90, "Rewound frame 90 trace_hash must match exactly");
    CHECK(machine_framebuffer_crc32() == fb_90, "Rewound frame 90 framebuffer must match exactly");

    /* Re-simulate forward from frame 90 to 180 with identical inputs -> must match frame 180 bit-for-bit */
    for (uint32_t f = 90u; f < 180u; ++f) {
        skyburner_input_apply_frame(&g_sb.input, events, ev_count, f);
        CHECK(machine_step_frame(250000u), "Re-forward step after rewind must succeed");
    }
    CHECK(machine_state_digest() == digest_180, "Re-forward from rewind frame 90 must match frame 180 digest");
    CHECK(machine_current_mem_hash() == mem_180, "Re-forward mem_hash must match frame 180");
    CHECK(cyc_trace_hash == trace_180, "Re-forward trace_hash must match frame 180");
    CHECK(machine_framebuffer_crc32() == fb_180, "Re-forward framebuffer CRC32 must match frame 180");
    CHECK(g_sb.apu.total_samples == apu_180, "Re-forward APU sample count must match frame 180");

    /* Drain remaining 29 slots cleanly and verify empty pop refusal */
    while (rewind_count(&rw) > 0) {
        CHECK(rewind_pop_and_restore(&rw, err, sizeof(err)), err);
    }
    CHECK(!rewind_pop_and_restore(&rw, err, sizeof(err)), "Empty rewind pop must return false cleanly");

    rewind_clear(&rw);
    rewind_shutdown(&rw);
    machine_shutdown();
}

static bool run_afterburner_script(const SkyburnerRom *rom, uint32_t frames,
                                   const SkyburnerInputEvent *events, size_t ev_count,
                                   SkyburnerGameplayHud *out_hud, CycHookStats *out_hstats) {
    if (!skyburner_game_register_hooks(false)) return false;
    if (!machine_init(rom, false, false)) return false;
    bool ok = machine_run_frames(frames, events, ev_count, 250000u);
    if (out_hud) *out_hud = cheats_read_hud_telemetry();
    if (out_hstats) cyc_hooks_stats(-1, out_hstats);
    machine_shutdown();
    return ok;
}

static void test_cheats_and_afterburner_mods(const SkyburnerRom *rom) {
    cheats_init();
    CHECK(!cheats_any_active(), "All cheats/mods must default OFF");
    CHECK(cheats_config_hash() == 0u, "Default cheats hash must be 0");

    char err[256];
    CHECK(!cheats_set_start_stage(25u), "Stage > 24 must be rejected");
    CHECK(!cheats_parse_and_add_ram_code("2000:05", err, sizeof(err)),
          "Address outside internal RAM ($0000-$07FF) must be rejected");
    CHECK(!cheats_parse_and_add_ram_code("BADCODE", err, sizeof(err)),
          "Malformed RAM cheat code must be rejected");
    CHECK(cheats_parse_and_add_ram_code("0050:42", err, sizeof(err)), err);
    CHECK(!cheats_parse_and_add_ram_code("0050:43", err, sizeof(err)),
          "Duplicate RAM cheat address must be rejected");
    cheats_clear_ram_freezes();

    /* Reversible RAM freeze test on live RAM */
    CHECK(skyburner_game_register_hooks(false), "Hook init for RAM freeze test");
    CHECK(machine_init(rom, false, false), "Machine init for RAM freeze test");
    g_sb.ram[0x0040u] = 0x12u;
    CHECK(cheats_add_ram_freeze(0x0040u, 0x99u, false, 0u, err, sizeof(err)), err);
    cheats_apply_frame();
    CHECK(g_sb.ram[0x0040u] == 0x99u, "RAM freeze must apply target value");
    CHECK(cheats_set_ram_freeze_enabled(0u, false), "Disabling RAM freeze must succeed");
    CHECK(g_sb.ram[0x0040u] == 0x12u, "Disabling RAM freeze must restore original RAM value");
    cheats_clear_ram_freezes();
    machine_shutdown();

    /* Script entering gameplay via Start on F160 and F220, firing 3 missiles at F820..F862 */
    SkyburnerInputEvent gp_events[] = {
        { 160u, 163u, NES_BTN_START, 0u },
        { 220u, 223u, NES_BTN_START, 0u },
        { 820u, 822u, NES_BTN_B, 0u },
        { 840u, 842u, NES_BTN_B, 0u },
        { 860u, 862u, NES_BTN_B, 0u },
    };
    size_t gp_count = sizeof(gp_events) / sizeof(gp_events[0]);

    /* 1. Stock baseline past 1st enemy hit (~frame 1834) */
    SkyburnerGameplayHud stock_hud = {0};
    CycHookStats stock_hs = {0};
    cheats_init();
    CHECK(run_afterburner_script(rom, 1900u, gp_events, gp_count, &stock_hud, &stock_hs),
          "1900-frame stock After Burner gameplay must complete");
    CHECK(stock_hud.verified_rom && stock_hud.in_gameplay, "HUD telemetry must confirm active Stage gameplay");
    CHECK(stock_hud.missiles < 70u, "Stock gameplay after pressing B must consume missiles");
    CHECK(stock_hud.lives == 2u, "Stock idle flight past frame 1834 must lose 1 life (3 -> 2)");
    CHECK(stock_hs.fired == 0u && stock_hs.mismatched == 0u, "Stock run must fire 0 gameplay hooks");

    /* 2. Infinite Missiles */
    SkyburnerGameplayHud miss_hud = {0};
    cheats_init();
    CHECK(cheats_set_infinite_missiles(true), "Enable infinite missiles");
    CHECK(run_afterburner_script(rom, 900u, gp_events, gp_count, &miss_hud, NULL),
          "900-frame infinite missiles run must complete");
    CHECK(miss_hud.in_gameplay && miss_hud.missiles == 70u,
          "Infinite missiles mod must keep missiles at 70 after firing B");

    /* 3. Invulnerability mod (blocks enemy collision hook at $D9F0) */
    SkyburnerGameplayHud inv_hud = {0};
    CycHookStats inv_hs = {0};
    cheats_init();
    CHECK(cheats_set_invulnerable(true), "Enable invulnerability mod");
    CHECK(run_afterburner_script(rom, 1900u, gp_events, gp_count, &inv_hud, &inv_hs),
          "1900-frame invulnerability run must complete");
    CHECK(inv_hs.fired > 100u && inv_hs.mismatched == 0u,
          "Enemy collision hook ($D9F0) must fire cleanly with 0 CRC mismatches");
    CHECK(inv_hud.lives == 3u && inv_hud.hit_state == 0u,
          "Invulnerability mod must keep player alive (3 lives, hit_state=0) past frame 1834");

    /* 4. Infinite Lives mod (prevents decrement at $E1F1 on crash) */
    SkyburnerGameplayHud lives_hud = {0};
    CycHookStats lives_hs = {0};
    cheats_init();
    CHECK(cheats_set_infinite_lives(true), "Enable infinite lives mod");
    CHECK(run_afterburner_script(rom, 1900u, gp_events, gp_count, &lives_hud, &lives_hs),
          "1900-frame infinite lives run must complete");
    CHECK(lives_hs.fired >= 1u && lives_hs.mismatched == 0u,
          "Life lost hook ($E1F1) must fire cleanly with 0 CRC mismatches");
    CHECK(lives_hud.lives == 3u, "Infinite lives mod must preserve 3 lives even after taking fatal hit");

    /* 5. Stage Select mod (start_stage=5 via hook at $DD12 -> $00C0=4 / HUD stage_num=5) */
    SkyburnerGameplayHud stg_hud = {0};
    CycHookStats stg_hs = {0};
    cheats_init();
    CHECK(cheats_set_start_stage(5u), "Enable start_stage=5");
    CHECK(run_afterburner_script(rom, 300u, gp_events, 2u, &stg_hud, &stg_hs),
          "300-frame Stage 5 select run must complete");
    CHECK(stg_hs.fired >= 1u && stg_hs.mismatched == 0u,
          "Stage init hook ($DD12) must fire cleanly with 0 CRC mismatches");
    CHECK(stg_hud.in_gameplay && stg_hud.stage_num == 5u,
          "Stage Select mod must warp directly into Stage 5 ($C0=4)");

    /* 6. Save state and Replay rejection when cheats config differs */
    CHECK(skyburner_game_register_hooks(false), "Init for cheat savestate/replay check");
    CHECK(machine_init(rom, false, false), "Machine init for cheat check");
    size_t sz = savestate_serialized_size();
    uint8_t *sbuf = (uint8_t *)malloc(sz);
    size_t swritten = 0;
    CHECK(sbuf != NULL && savestate_save_buffer(sbuf, sz, &swritten), "Save state with start_stage=5");
    SkyburnerReplay crep;
    replay_init(&crep, 60u, false, false);

    cheats_init();
    CHECK(cheats_config_hash() == 0u, "Disabling all cheats must return hash to 0");
    CHECK(!savestate_load_buffer(sbuf, sz, err, sizeof(err)),
          "Savestate recorded with cheats ON must be rejected when cheats are OFF");
    uint32_t df = 0;
    CHECK(!replay_verify_playback(&crep, false, &df, err, sizeof(err)),
          "Replay recorded with cheats ON must be rejected when cheats are OFF");
    free(sbuf);
    replay_free(&crep);
    machine_shutdown();

    /* 7. Confirm stock 180-frame hashes remain bit-exact after disabling cheats */
    RunSnapshot clean_after = {0};
    CHECK(run_scenario(rom, 180u, false, NULL, 0, &clean_after, NULL), "Post-cheat 180f stock run");
    CHECK(clean_after.trace_hash == 0x1532E946F441C85CULL &&
          clean_after.mem_hash == 0x5F871E66F745FE3FULL &&
          clean_after.fb_crc32 == 0x7DD215DBu &&
          clean_after.state_digest == 0x7BB9121747BBBD2DULL,
          "Disabling cheats must restore exact bit-for-bit stock boot parity");
}

static bool run_stage_sweep(const SkyburnerRom *rom, uint32_t frames,
                            const SkyburnerInputEvent *events, size_t ev_count,
                            SkyburnerGameplayHud *out_hud, CycHookStats *out_hstats,
                            uint64_t *out_interp, size_t *out_misses) {
    if (!skyburner_game_register_hooks(false)) return false;
    if (!machine_init(rom, false, false)) return false;
    machine_miss_log_enable(true);
    bool ok = machine_run_frames(frames, events, ev_count, 250000u);
    if (out_hud) *out_hud = cheats_read_hud_telemetry();
    if (out_hstats) cyc_hooks_stats(-1, out_hstats);
    if (out_interp) *out_interp = g_sb.stats.interp_steps;
    if (out_misses) *out_misses = machine_miss_log_count();
    machine_miss_log_enable(false);
    machine_shutdown();
    return ok;
}

static void test_multistage_coverage_and_canyon_invuln(const SkyburnerRom *rom) {
    SkyburnerInputEvent sweep_events[] = {
        { 160u, 163u, NES_BTN_START, 0u },
        { 220u, 223u, NES_BTN_START, 0u },
        { 300u, 450u, NES_BTN_RIGHT | NES_BTN_A, 0u },
        { 451u, 620u, NES_BTN_LEFT | NES_BTN_B, 0u },
        { 630u, 632u, NES_BTN_SELECT, 0u },
        { 670u, 672u, NES_BTN_SELECT, 0u },
        { 700u, 880u, NES_BTN_DOWN | NES_BTN_RIGHT | NES_BTN_A, 0u },
    };
    size_t sweep_cnt = sizeof(sweep_events) / sizeof(sweep_events[0]);

    /* 1. Stage 4 (Refuel): high native coverage & missiles resupplied */
    SkyburnerGameplayHud s4_hud = {0};
    CycHookStats s4_hs = {0};
    uint64_t s4_interp = 0;
    cheats_init();
    CHECK(cheats_set_start_stage(4u) && cheats_set_invulnerable(true) && cheats_set_infinite_missiles(true),
          "Configure Stage 4 refuel mod test");
    CHECK(run_stage_sweep(rom, 900u, sweep_events, sweep_cnt, &s4_hud, &s4_hs, &s4_interp, NULL),
          "900-frame Stage 4 refuel sweep must complete");
    CHECK(s4_hud.in_gameplay && s4_hud.stage_num == 4u && s4_hud.missiles >= 70u,
          "Stage 4 refuel run must reach active Stage 4 with resupplied missiles");
    CHECK(s4_interp < 2000u && s4_hs.mismatched == 0u,
          "Seeded Stage 4 refuel must stay overwhelmingly native with 0 hook mismatches");

    /* 2. Stage 9 (Canyon): canyon invulnerability hook ($E14C) + seeded native coverage */
    SkyburnerGameplayHud s9_hud = {0};
    CycHookStats s9_hs = {0};
    uint64_t s9_interp = 0;
    cheats_init();
    CHECK(cheats_set_start_stage(9u) && cheats_set_invulnerable(true) && cheats_set_infinite_missiles(true),
          "Configure Stage 9 canyon mod test");
    CHECK(run_stage_sweep(rom, 900u, sweep_events, sweep_cnt, &s9_hud, &s9_hs, &s9_interp, NULL),
          "900-frame Stage 9 canyon sweep must complete");
    CHECK(s9_hud.in_gameplay && s9_hud.stage_num == 9u && s9_hud.lives == 3u,
          "Stage 9 canyon invulnerability ($E14C) must preserve all 3 lives");
    CHECK(s9_interp < 2000u && s9_hs.fired > 50u && s9_hs.mismatched == 0u,
          "Seeded Stage 9 canyon must execute overwhelmingly natively with 0 hook mismatches");

    /* 3. Stage 24 -> 25 (Ending): native execution without hang or jam */
    SkyburnerGameplayHud s24_hud = {0};
    CycHookStats s24_hs = {0};
    uint64_t s24_interp = 0;
    cheats_init();
    CHECK(cheats_set_start_stage(24u) && cheats_set_invulnerable(true) && cheats_set_infinite_missiles(true),
          "Configure Stage 24 ending test");
    CHECK(run_stage_sweep(rom, 900u, sweep_events, sweep_cnt, &s24_hud, &s24_hs, &s24_interp, NULL),
          "900-frame Stage 24->25 ending run must complete cleanly");
    CHECK(s24_hud.stage_num == 25u && s24_interp < 2500u && s24_hs.mismatched == 0u,
          "Stage 24 must advance cleanly into Stage 25 Ending natively");

    /* Reset cheats and leave clean stock state */
    cheats_init();
}

static void test_menu_state_and_savestate_thumbnails(const SkyburnerRom *rom) {
    /* 1. Menu state machine transitions across all 4 tabs + startup Pure/Enhanced chooser */
    SkyburnerMenuState ms;
    menu_state_init(&ms);
    CHECK(!ms.open && !ms.startup_prompt && !ms.locked_pure &&
          ms.tab == SB_MENU_TAB_GAME && ms.selected_slot == 0 && !ms.capturing_bind,
          "Menu state must initialize closed on GAME tab slot 0");
    CHECK(strcmp(menu_state_mode_label(false), "Pure") == 0 &&
          strcmp(menu_state_mode_label(true), "Enhanced") == 0,
          "Mode labels must report Pure and Enhanced");

    /* Startup Pure selection locks out all menu access */
    menu_state_open_startup(&ms, 0);
    CHECK(ms.startup_prompt && ms.startup_cursor == 0 && !ms.open && !ms.locked_pure,
          "Startup prompt must initialize open on Pure cursor");
    SkyburnerMenuCmd cmd = menu_state_handle_nav(&ms, SB_MENU_NAV_DOWN);
    CHECK(ms.startup_cursor == 1 && cmd.type == SB_MENU_CMD_NONE,
          "DOWN on startup prompt selects Enhanced card");
    menu_state_handle_nav(&ms, SB_MENU_NAV_UP);
    CHECK(ms.startup_cursor == 0, "UP on startup prompt returns to Pure card");
    cmd = menu_state_handle_nav(&ms, SB_MENU_NAV_CONFIRM);
    CHECK(cmd.type == SB_MENU_CMD_SELECT_PURE && !ms.startup_prompt && ms.locked_pure && !ms.open,
          "Confirming Pure emits SELECT_PURE and locks all menus");
    cmd = menu_state_handle_nav(&ms, SB_MENU_NAV_TOGGLE);
    CHECK(!ms.open && cmd.type == SB_MENU_CMD_NONE, "Menu toggle must be blocked in Pure mode");
    menu_state_open(&ms, true);
    CHECK(!ms.open, "Direct menu_state_open must stay blocked while Pure mode is locked");

    /* Startup Enhanced selection unlocks overlay menu */
    menu_state_open_startup(&ms, 1);
    cmd = menu_state_handle_nav(&ms, SB_MENU_NAV_CONFIRM);
    CHECK(cmd.type == SB_MENU_CMD_SELECT_ENHANCED && !ms.startup_prompt && !ms.locked_pure,
          "Confirming Enhanced emits SELECT_ENHANCED and unlocks menus");

    /* Nav inputs ignored when closed */
    cmd = menu_state_handle_nav(&ms, SB_MENU_NAV_CONFIRM);
    CHECK(cmd.type == SB_MENU_CMD_NONE && !ms.open, "Confirm ignored when menu closed");

    cmd = menu_state_handle_nav(&ms, SB_MENU_NAV_TOGGLE);
    CHECK(ms.open && cmd.type == SB_MENU_CMD_NONE, "Toggle opens closed menu");

    /* Tab wrapping NEXT/PREV */
    menu_state_handle_nav(&ms, SB_MENU_NAV_PREV_TAB);
    CHECK(ms.tab == SB_MENU_TAB_DISPLAY, "PREV_TAB from GAME wraps to DISP");
    menu_state_handle_nav(&ms, SB_MENU_NAV_NEXT_TAB);
    CHECK(ms.tab == SB_MENU_TAB_GAME, "NEXT_TAB from DISP wraps to GAME");

    /* Item cursor wrapping on GAME (9 items, row 1 is Pure/Extended Mode) */
    menu_state_handle_nav(&ms, SB_MENU_NAV_UP);
    CHECK(ms.cursor[SB_MENU_TAB_GAME] == 8, "UP wraps cursor to bottom item on GAME");
    menu_state_handle_nav(&ms, SB_MENU_NAV_DOWN);
    CHECK(ms.cursor[SB_MENU_TAB_GAME] == 0, "DOWN wraps cursor back to Resume Game");
    menu_state_handle_nav(&ms, SB_MENU_NAV_DOWN); /* Row 1: Run Mode */
    cmd = menu_state_handle_nav(&ms, SB_MENU_NAV_CONFIRM);
    CHECK(cmd.type == SB_MENU_CMD_TOGGLE_EXTENDED_MODE, "Row 1 on GAME toggles Pure/Extended Mode");

    /* Slot cycling & save/load slot commands (rows 3..5) */
    menu_state_handle_nav(&ms, SB_MENU_NAV_DOWN); /* Row 2: Reset */
    menu_state_handle_nav(&ms, SB_MENU_NAV_DOWN); /* Row 3: Slot */
    menu_state_handle_nav(&ms, SB_MENU_NAV_LEFT);
    CHECK(ms.selected_slot == 3, "LEFT on Slot row wraps 0 -> 3");
    menu_state_handle_nav(&ms, SB_MENU_NAV_RIGHT);
    menu_state_handle_nav(&ms, SB_MENU_NAV_RIGHT);
    CHECK(ms.selected_slot == 1, "RIGHT advances Slot row 3 -> 0 -> 1");
    menu_state_handle_nav(&ms, SB_MENU_NAV_DOWN); /* Row 4: Save */
    cmd = menu_state_handle_nav(&ms, SB_MENU_NAV_CONFIRM);
    CHECK(cmd.type == SB_MENU_CMD_SAVE_SLOT && cmd.arg == 1, "Save dispatches SAVE_SLOT(1)");
    menu_state_handle_nav(&ms, SB_MENU_NAV_DOWN); /* Row 5: Load */
    cmd = menu_state_handle_nav(&ms, SB_MENU_NAV_CONFIRM);
    CHECK(cmd.type == SB_MENU_CMD_LOAD_SLOT && cmd.arg == 1, "Load dispatches LOAD_SLOT(1)");

    /* Slot path helper */
    char spath[64];
    menu_state_slot_path(0, "custom0.sbs", spath, sizeof(spath));
    CHECK(strcmp(spath, "custom0.sbs") == 0, "Slot 0 honors custom override path");
    menu_state_slot_path(2, "custom0.sbs", spath, sizeof(spath));
    CHECK(strcmp(spath, "skyburner_slot2.sbs") == 0, "Slot 2 resolves to skyburner_slot2.sbs");

    /* MODS tab transitions (9 items) */
    menu_state_handle_nav(&ms, SB_MENU_NAV_NEXT_TAB);
    CHECK(ms.tab == SB_MENU_TAB_MODS, "Moved to MODS tab");
    cmd = menu_state_handle_nav(&ms, SB_MENU_NAV_CONFIRM); /* Row 0: 2-Jet Co-op */
    CHECK(cmd.type == SB_MENU_CMD_TOGGLE_COOP_2JETS, "Row 0 on MODS toggles 2-Jet Co-op");
    menu_state_handle_nav(&ms, SB_MENU_NAV_DOWN); /* Row 1: Co-op Lives */
    cmd = menu_state_handle_nav(&ms, SB_MENU_NAV_RIGHT);
    CHECK(cmd.type == SB_MENU_CMD_CYCLE_COOP_LIVES, "Row 1 on MODS cycles Co-op lives policy");
    menu_state_handle_nav(&ms, SB_MENU_NAV_DOWN); /* Row 2: Invuln */
    cmd = menu_state_handle_nav(&ms, SB_MENU_NAV_CONFIRM);
    CHECK(cmd.type == SB_MENU_CMD_TOGGLE_INVULN, "Row 2 on MODS toggles invulnerability");
    menu_state_handle_nav(&ms, SB_MENU_NAV_DOWN);
    menu_state_handle_nav(&ms, SB_MENU_NAV_DOWN);
    menu_state_handle_nav(&ms, SB_MENU_NAV_DOWN); /* Row 5: Start Stage */
    cmd = menu_state_handle_nav(&ms, SB_MENU_NAV_RIGHT);
    CHECK(cmd.type == SB_MENU_CMD_STEP_START_STAGE && cmd.arg == 1, "RIGHT increments Start Stage");
    menu_state_handle_nav(&ms, SB_MENU_NAV_DOWN);
    menu_state_handle_nav(&ms, SB_MENU_NAV_DOWN); /* Row 7: Apply Stage & Reset */
    cmd = menu_state_handle_nav(&ms, SB_MENU_NAV_CONFIRM);
    CHECK(cmd.type == SB_MENU_CMD_APPLY_STAGE_RESET, "Confirm Apply Stage dispatches APPLY_STAGE_RESET");
    menu_state_handle_nav(&ms, SB_MENU_NAV_DOWN); /* Row 8: Disable All Mods & Co-op */
    cmd = menu_state_handle_nav(&ms, SB_MENU_NAV_CONFIRM);
    CHECK(cmd.type == SB_MENU_CMD_CLEAR_CHEATS, "Confirm Disable All Mods dispatches CLEAR_CHEATS");

    /* CTRL tab bind capture + BACK cancel keeps menu open */
    menu_state_handle_nav(&ms, SB_MENU_NAV_NEXT_TAB);
    CHECK(ms.tab == SB_MENU_TAB_CONTROLS, "Moved to CTRL tab");
    for (int i = 0; i < (int)SB_ACT_A; ++i) {
        menu_state_handle_nav(&ms, SB_MENU_NAV_DOWN);
    }
    cmd = menu_state_handle_nav(&ms, SB_MENU_NAV_CONFIRM);
    CHECK(ms.capturing_bind && ms.capture_action == SB_ACT_A &&
          cmd.type == SB_MENU_CMD_START_BIND_ACTION && cmd.arg == (int)SB_ACT_A,
          "Confirm on CTRL action enters capture mode for SB_ACT_A");
    cmd = menu_state_handle_nav(&ms, SB_MENU_NAV_BACK);
    CHECK(!ms.capturing_bind && ms.open && cmd.type == SB_MENU_CMD_NONE,
          "BACK while capturing cancels bind without closing menu");

    ms.cursor[SB_MENU_TAB_CONTROLS] = 9;
    cmd = menu_state_handle_nav(&ms, SB_MENU_NAV_RIGHT);
    CHECK(cmd.type == SB_MENU_CMD_CYCLE_PRESET && cmd.arg == 1, "Preset row cycles preset");
    menu_state_handle_nav(&ms, SB_MENU_NAV_DOWN);
    cmd = menu_state_handle_nav(&ms, SB_MENU_NAV_LEFT);
    CHECK(cmd.type == SB_MENU_CMD_STEP_DEADZONE && cmd.arg == -1, "Deadzone row steps down on LEFT");

    /* DISP tab transitions (11 items) & BACK closes menu */
    menu_state_handle_nav(&ms, SB_MENU_NAV_NEXT_TAB);
    CHECK(ms.tab == SB_MENU_TAB_DISPLAY, "Moved to DISP tab");
    menu_state_handle_nav(&ms, SB_MENU_NAV_DOWN); /* Row 1: Aspect */
    cmd = menu_state_handle_nav(&ms, SB_MENU_NAV_RIGHT);
    CHECK(cmd.type == SB_MENU_CMD_CYCLE_ASPECT && cmd.arg == 1, "Row 1 cycles aspect mode");
    menu_state_handle_nav(&ms, SB_MENU_NAV_DOWN); /* Row 2: Resolution */
    cmd = menu_state_handle_nav(&ms, SB_MENU_NAV_RIGHT);
    CHECK(cmd.type == SB_MENU_CMD_CYCLE_RESOLUTION && cmd.arg == 1, "Row 2 cycles resolution preset");
    menu_state_handle_nav(&ms, SB_MENU_NAV_DOWN); /* Row 3: 21:9 Static Cam */
    cmd = menu_state_handle_nav(&ms, SB_MENU_NAV_CONFIRM);
    CHECK(cmd.type == SB_MENU_CMD_TOGGLE_WIDE_STATIC_CAM, "Row 3 toggles 21:9 static camera");
    menu_state_handle_nav(&ms, SB_MENU_NAV_DOWN); /* Row 4: Wide Wings */
    cmd = menu_state_handle_nav(&ms, SB_MENU_NAV_CONFIRM);
    CHECK(cmd.type == SB_MENU_CMD_TOGGLE_WIDE_WINGS, "Row 4 toggles ultrawide wings");
    menu_state_handle_nav(&ms, SB_MENU_NAV_DOWN); /* Row 5: Scanlines */
    cmd = menu_state_handle_nav(&ms, SB_MENU_NAV_RIGHT);
    CHECK(cmd.type == SB_MENU_CMD_CYCLE_SCANLINES && cmd.arg == 1, "Row 5 cycles scanlines");
    ms.cursor[SB_MENU_TAB_DISPLAY] = 8; /* Row 8: Mini HUD */
    cmd = menu_state_handle_nav(&ms, SB_MENU_NAV_CONFIRM);
    CHECK(cmd.type == SB_MENU_CMD_TOGGLE_HUD_BANNER, "Row 8 on DISP toggles HUD banner");
    ms.cursor[SB_MENU_TAB_DISPLAY] = 10; /* Row 10: Reset Display Defaults */
    cmd = menu_state_handle_nav(&ms, SB_MENU_NAV_CONFIRM);
    CHECK(cmd.type == SB_MENU_CMD_RESET_DISPLAY, "Row 10 on DISP resets display defaults");
    cmd = menu_state_handle_nav(&ms, SB_MENU_NAV_BACK);
    CHECK(!ms.open && cmd.type == SB_MENU_CMD_CLOSE, "BACK when open closes menu");

    /* 2. Save state inspection & 64x60 thumbnail extraction */
    cheats_init();
    skyburner_game_register_hooks(false);
    CHECK(machine_init(rom, false, false), "Init machine for save slot thumbnail test");
    for (int f = 0; f < 180; ++f) {
        CHECK(machine_step_frame(250000u), "Step frame in thumbnail save test");
    }

    char err[256];
    const char *slot0 = "_test_slot0.sbs";
    const char *slot1 = "_test_slot1.sbs";
    CHECK(savestate_save_file(slot0, err, sizeof(err)), "Save _test_slot0.sbs at frame 180");

    for (int f = 0; f < 10; ++f) {
        CHECK(machine_step_frame(250000u), "Advance 10 frames before _test_slot1.sbs");
    }
    CHECK(savestate_save_file(slot1, err, sizeof(err)), "Save _test_slot1.sbs at frame 190");

    SkyburnerSaveSlotInfo info = {0};
    uint32_t thumb[SKYBURNER_THUMB_WIDTH * SKYBURNER_THUMB_HEIGHT];
    CHECK(!savestate_inspect_file("_nonexistent_slot_xyz.sbs", &info, thumb) &&
          !info.exists && !info.valid_format,
          "Inspecting missing file must report exists=false valid_format=false");

    memset(thumb, 0, sizeof(thumb));
    CHECK(savestate_inspect_file(slot0, &info, thumb), "Inspect valid _test_slot0.sbs must succeed");
    CHECK(info.exists && info.valid_format && info.compatible &&
          info.frames_executed == 180u && info.cheats_hash == 0u &&
          strcmp(info.status_reason, "Ready") == 0,
          "Slot 0 inspection metadata must match 180 stock frames and Ready status");

    uint32_t first_px = thumb[0];
    bool has_variance = false;
    bool all_opaque = true;
    for (size_t i = 0; i < (size_t)(SKYBURNER_THUMB_WIDTH * SKYBURNER_THUMB_HEIGHT); ++i) {
        if ((thumb[i] & 0xFF000000u) != 0xFF000000u) all_opaque = false;
        if (thumb[i] != first_px) has_variance = true;
    }
    CHECK(all_opaque && has_variance, "Extracted 64x60 thumbnail must be opaque with real image variance");

    /* Cheats hash change must mark slot as valid format but incompatible */
    CHECK(cheats_set_infinite_lives(true), "Enable infinite lives to test slot compatibility check");
    CHECK(savestate_inspect_file(slot0, &info, NULL), "Inspect still succeeds on valid format");
    CHECK(info.valid_format && !info.compatible && strstr(info.status_reason, "Cheats") != NULL,
          "Active cheat mismatch must mark slot incompatible cleanly");
    cheats_init();

    /* Corrupt payload byte inside _test_slot1.sbs */
    FILE *fp = fopen(slot1, "r+b");
    CHECK(fp != NULL, "Open _test_slot1.sbs to corrupt 1 byte");
    if (fp) {
        fseek(fp, 256L, SEEK_SET);
        int b = fgetc(fp);
        fseek(fp, 256L, SEEK_SET);
        fputc((b >= 0 ? b : 0) ^ 0x5Au, fp);
        fclose(fp);
    }
    CHECK(!savestate_inspect_file(slot1, &info, thumb) &&
          info.exists && !info.valid_format && !info.compatible,
          "Corrupted save slot must fail CRC32 validation during inspection");

    remove(slot0);
    remove(slot1);
    machine_shutdown();
    cheats_init();
}

static void test_host_config_persistence(void) {
    SkyburnerHostConfig cfg;
    host_config_set_defaults(&cfg);
    CHECK(cfg.version == SKYBURNER_HOST_CONFIG_VERSION &&
          !cfg.extended_mode && !cfg.coop_2jets && cfg.coop_lives_policy == 0 &&
          !cfg.integer_scale && !cfg.aspect_4_3 &&
          cfg.aspect_mode == SB_ASPECT_21_9 && cfg.resolution_preset == SB_RES_AUTO &&
          !cfg.ultrawide_wings && cfg.wide_static_camera &&
          cfg.scanlines == SB_SCANLINES_OFF && !cfg.hud_banner &&
          !cfg.audio_muted && !cfg.fullscreen && cfg.window_scale == 3,
          "Host defaults must keep Pure startup with 21:9 static-camera display defaults");

    int rw = 0, rh = 0;
    host_config_resolution_dims_for_aspect(SB_RES_AUTO, SB_ASPECT_21_9, 3, true, &rw, &rh);
    CHECK(rw == 1680 && rh == 720, "Auto 21:9 at scale 3 must resolve to 1680x720");
    host_config_resolution_dims(SB_RES_4K, 3, &rw, &rh);
    CHECK(rw == 3840 && rh == 2160, "4K preset must resolve to 3840x2160");
    host_config_resolution_dims(SB_RES_21_9_1440, 3, &rw, &rh);
    CHECK(rw == 3440 && rh == 1440, "21:9-1440p preset must resolve to 3440x1440");
    host_config_resolution_dims(SB_RES_32_9_1440, 3, &rw, &rh);
    CHECK(rw == 5120 && rh == 1440, "32:9-1440p preset must resolve to 5120x1440");

    cfg.extended_mode = true;
    cfg.coop_2jets = true;
    cfg.coop_lives_policy = 1;
    cfg.integer_scale = true;
    cfg.aspect_mode = SB_ASPECT_21_9;
    cfg.resolution_preset = SB_RES_4K;
    cfg.ultrawide_wings = true;
    cfg.wide_static_camera = false;
    cfg.scanlines = SB_SCANLINES_MEDIUM;
    cfg.hud_banner = true;
    cfg.audio_muted = true;
    cfg.fullscreen = true;
    cfg.window_scale = 4;

    const char *path = "_test_host_settings.cfg";
    char err[256];
    CHECK(host_config_save_file(&cfg, path, err, sizeof(err)), "Save host settings INI");

    SkyburnerHostConfig loaded;
    host_config_set_defaults(&loaded);
    CHECK(host_config_load_file(path, &loaded, err, sizeof(err)), "Load saved host settings INI");
    CHECK(loaded.extended_mode && loaded.coop_2jets && loaded.coop_lives_policy == 1 &&
          loaded.integer_scale && loaded.aspect_mode == SB_ASPECT_21_9 && !loaded.aspect_4_3 &&
          loaded.resolution_preset == SB_RES_4K && loaded.ultrawide_wings && !loaded.wide_static_camera &&
          loaded.scanlines == SB_SCANLINES_MEDIUM && loaded.hud_banner &&
          loaded.audio_muted && loaded.fullscreen && loaded.window_scale == 4,
          "Loaded host settings must match all persisted Pure/Extended/2-Jet/21:9 Static Cam/4K fields");

    /* Legacy version=1 file using aspect_4_3=1 without aspect_mode must map cleanly */
    const char *legacy_path = "_test_host_settings_legacy.cfg";
    FILE *fp = fopen(legacy_path, "w");
    CHECK(fp != NULL, "Write legacy host settings file");
    if (fp) {
        fprintf(fp, "version=1\naspect_4_3=1\nscanlines=light\n");
        fclose(fp);
    }
    SkyburnerHostConfig legacy_cfg;
    host_config_set_defaults(&legacy_cfg);
    CHECK(host_config_load_file(legacy_path, &legacy_cfg, err, sizeof(err)) &&
          legacy_cfg.aspect_4_3 && legacy_cfg.aspect_mode == SB_ASPECT_4_3 &&
          legacy_cfg.scanlines == SB_SCANLINES_LIGHT && !legacy_cfg.extended_mode,
          "Legacy host settings INI must map aspect_4_3=1 to SB_ASPECT_4_3");
    remove(legacy_path);

    /* Transactional rejection of malformed / invalid files leaves loaded untouched */
    const char *bad_path = "_test_host_settings_bad.cfg";
    fp = fopen(bad_path, "w");
    CHECK(fp != NULL, "Write malformed host settings test file");
    if (fp) {
        fprintf(fp, "version=99\naspect_4_3=0\n");
        fclose(fp);
    }
    CHECK(!host_config_load_file(bad_path, &loaded, err, sizeof(err)),
          "Reject unsupported host settings version");
    CHECK(loaded.extended_mode && loaded.resolution_preset == SB_RES_4K && loaded.window_scale == 4,
          "Failed host_config_load_file must not mutate destination struct");

    fp = fopen(bad_path, "w");
    if (fp) {
        fprintf(fp, "version=1\naspect_mode=99:1\n");
        fclose(fp);
    }
    CHECK(!host_config_load_file(bad_path, &loaded, err, sizeof(err)),
          "Reject invalid aspect_mode in host settings");

    fp = fopen(bad_path, "w");
    if (fp) {
        fprintf(fp, "version=1\nresolution=16k\n");
        fclose(fp);
    }
    CHECK(!host_config_load_file(bad_path, &loaded, err, sizeof(err)),
          "Reject invalid resolution preset in host settings");

    fp = fopen(bad_path, "w");
    if (fp) {
        fprintf(fp, "version=1\ncoop_lives=unlimited\n");
        fclose(fp);
    }
    CHECK(!host_config_load_file(bad_path, &loaded, err, sizeof(err)),
          "Reject invalid coop_lives policy in host settings");

    fp = fopen(bad_path, "w");
    if (fp) {
        fprintf(fp, "version=1\nscanlines=crt_ultra\n");
        fclose(fp);
    }
    CHECK(!host_config_load_file(bad_path, &loaded, err, sizeof(err)),
          "Reject invalid scanlines mode in host settings");

    fp = fopen(bad_path, "w");
    if (fp) {
        fprintf(fp, "version=1\nwindow_scale=9\n");
        fclose(fp);
    }
    CHECK(!host_config_load_file(bad_path, &loaded, err, sizeof(err)),
          "Reject out-of-range window_scale in host settings");

    fp = fopen(bad_path, "w");
    if (fp) {
        fprintf(fp, "version=1\nunknown_key=1\n");
        fclose(fp);
    }
    CHECK(!host_config_load_file(bad_path, &loaded, err, sizeof(err)),
          "Reject unknown key in host settings");

    remove(path);
    remove(bad_path);
}

static void test_rollback_netplay_determinism_and_handshake(const SkyburnerRom *rom) {
    cheats_init();
    skyburner_game_register_hooks(false);
    CHECK(machine_init(rom, false, false), "Init machine for rollback netplay tests");

    char err[256];
    SkyburnerNetHandshake hs0, hs1;
    netplay_build_local_handshake(0u, 2u, 16u, 0u, &hs0);
    netplay_build_local_handshake(1u, 2u, 16u, 0u, &hs1);
    CHECK(netplay_validate_handshake(&hs0, &hs1, err, sizeof(err)),
          "Compatible 2P stock handshakes must validate cleanly");

    /* Cheats hash must match on both peers or be rejected */
    CHECK(cheats_set_invulnerable(true), "Enable invulnerability to verify cheats_config_hash sync");
    SkyburnerNetHandshake ch0, ch1;
    netplay_build_local_handshake(0u, 2u, 16u, 0u, &ch0);
    netplay_build_local_handshake(1u, 2u, 16u, 0u, &ch1);
    CHECK(ch0.cheats_hash != 0u && netplay_validate_handshake(&ch0, &ch1, err, sizeof(err)),
          "Matching cheats_config_hash on both peers must validate");
    CHECK(!netplay_validate_handshake(&hs0, &ch1, err, sizeof(err)),
          "Mismatched cheats_config_hash must be rejected before match starts");
    cheats_init();

    /* Reject protocol, ROM, build hash, SOCD, hooks, and seat collisions */
    SkyburnerNetHandshake bad = hs1;
    bad.protocol_version = 99u;
    CHECK(!netplay_validate_handshake(&hs0, &bad, err, sizeof(err)), "Reject protocol version mismatch");

    bad = hs1;
    bad.rom_sha256[0] ^= 0x01;
    CHECK(!netplay_validate_handshake(&hs0, &bad, err, sizeof(err)), "Reject ROM SHA-256 mismatch");

    bad = hs1;
    bad.recomp_prg_hash ^= 1u;
    CHECK(!netplay_validate_handshake(&hs0, &bad, err, sizeof(err)), "Reject build PRG hash mismatch");

    bad = hs1;
    bad.socd_neutral = 1u;
    CHECK(!netplay_validate_handshake(&hs0, &bad, err, sizeof(err)), "Reject SOCD policy mismatch");

    bad = hs1;
    bad.hooks_enabled = 1u;
    CHECK(!netplay_validate_handshake(&hs0, &bad, err, sizeof(err)), "Reject hooks_enabled policy mismatch");

    bad = hs1;
    bad.local_seat = 0u;
    CHECK(!netplay_validate_handshake(&hs0, &bad, err, sizeof(err)), "Reject colliding player seat 0==0");

    /* Packet encode/decode round-trip and corruption rejection */
    SkyburnerNetPacket pkt_in = {0}, pkt_out = {0};
    pkt_in.type = SB_NET_PKT_INPUT;
    pkt_in.input.seat = 1u;
    pkt_in.input.latest_frame = 42u;
    pkt_in.input.ack_frame = 36u;
    pkt_in.input.count = SKYBURNER_NETPLAY_INPUT_REDUNDANCY;
    for (uint8_t i = 0; i < SKYBURNER_NETPLAY_INPUT_REDUNDANCY; ++i) {
        pkt_in.input.buttons[i] = (uint8_t)(0x10u + i);
    }
    uint8_t wire[SKYBURNER_NETPLAY_MAX_PACKET];
    size_t wlen = 0;
    CHECK(netplay_packet_encode(&pkt_in, wire, sizeof(wire), &wlen), "Encode redundant INPUT packet");
    CHECK(netplay_packet_decode(wire, wlen, &pkt_out, err, sizeof(err)) &&
          pkt_out.type == SB_NET_PKT_INPUT &&
          pkt_out.input.latest_frame == 42u &&
          pkt_out.input.count == SKYBURNER_NETPLAY_INPUT_REDUNDANCY &&
          pkt_out.input.buttons[7] == 0x17u,
          "Decode INPUT packet round-trip");

    wire[10] ^= 0xFFu;
    CHECK(!netplay_packet_decode(wire, wlen, &pkt_out, err, sizeof(err)),
          "Corrupted packet CRC32 must be rejected");
    CHECK(!netplay_packet_decode(wire, 8u, &pkt_out, err, sizeof(err)),
          "Truncated netplay packet must be rejected");

    /* Policy lock boundaries while online vs offline */
    SkyburnerNetSession s0 = {0}, s1 = {0};
    CHECK(netplay_init(&s0, &hs0, 30u, false, err, sizeof(err)) &&
          netplay_init(&s1, &hs1, 30u, false, err, sizeof(err)),
          "Initialize netplay sessions for policy check");
    CHECK(netplay_is_online(&s0) && !netplay_allows_savestate(&s0) &&
          !netplay_allows_rewind(&s0) && !netplay_allows_cheat_mutation(&s0) &&
          !netplay_allows_socd_mutation(&s0),
          "Online session must lock savestates, rewind, cheat changes, and SOCD changes");
    SkyburnerNetPacket disc_pkt = {0};
    CHECK(netplay_disconnect(&s0, "Test done", &disc_pkt) &&
          !netplay_is_online(&s0) && netplay_allows_savestate(&s0) &&
          netplay_allows_rewind(&s0) && netplay_allows_cheat_mutation(&s0) &&
          netplay_allows_socd_mutation(&s0),
          "Offline/disconnected session restores local host features");
    netplay_shutdown(&s0);
    netplay_shutdown(&s1);

    /* Full 2-peer virtual network rollback convergence (latency + jitter + packet drops) */
    SkyburnerNetSelfTestResult nres = {0};
    CHECK(netplay_run_selftest(240u, false, &nres, err, sizeof(err)),
          "240-frame 2-peer rollback netplay self-test must pass");
    CHECK(nres.converged &&
          nres.peer0_rollbacks > 0u && nres.peer1_rollbacks > 0u &&
          nres.packets_dropped > 0u && nres.sync_checks_passed >= 4u &&
          nres.peer0_digest == nres.ref_digest && nres.peer1_digest == nres.ref_digest &&
          nres.peer0_fb_crc32 == nres.ref_fb_crc32 && nres.peer1_fb_crc32 == nres.ref_fb_crc32,
          "Both netplay peers must execute real rollbacks under packet loss and converge bit-for-bit to reference");

    /* Forced mid-match desync must be detected cleanly via SYNC_CHECK */
    SkyburnerNetSelfTestResult dres = {0};
    err[0] = '\0';
    CHECK(!netplay_run_selftest(150u, true, &dres, err, sizeof(err)) &&
          !dres.converged &&
          (strstr(err, "desync") != NULL || strstr(err, "Desync") != NULL),
          "Injected RAM corruption must trigger netplay SYNC_CHECK desync detection");

    machine_shutdown();
    cheats_init();
}

static void test_coop_2jets_extended_mode(const SkyburnerRom *rom) {
    cheats_init();
    coop_init();
    CHECK(!coop_is_enabled() && coop_config_hash() == 0u && cheats_config_hash() == 0u,
          "2-Jet Co-op [EXT] must default OFF in Pure mode with hash=0");

    /* Start gameplay and exercise P2 flight, Vulcan, Missiles, Pause, and compositing */
    SkyburnerInputEvent coop_events[] = {
        { 160u, 163u, NES_BTN_START, 0u },
        { 220u, 223u, NES_BTN_START, 0u },
        { 780u, 830u, NES_BTN_RIGHT, NES_BTN_LEFT | NES_BTN_UP | NES_BTN_A },
        { 831u, 870u, NES_BTN_LEFT, NES_BTN_RIGHT | NES_BTN_DOWN | NES_BTN_B },
        { 875u, 877u, NES_BTN_SELECT, 0u }, /* Pause */
        { 890u, 900u, 0u, NES_BTN_RIGHT | NES_BTN_A }, /* Ignored while paused */
        { 905u, 907u, NES_BTN_SELECT, 0u }, /* Unpause */
        { 910u, 940u, 0u, NES_BTN_LEFT | NES_BTN_B },
    };
    size_t ev_cnt = sizeof(coop_events) / sizeof(coop_events[0]);

    CHECK(coop_set_enabled(true), "Enable 2-Jet Co-op [EXT]");
    coop_set_lives_policy(SB_COOP_LIVES_INDEPENDENT);
    CHECK(coop_is_enabled() && coop_config_hash() != 0u && cheats_config_hash() != 0u,
          "2-Jet Co-op [EXT] must contribute non-zero mode hash");

    CHECK(skyburner_game_register_hooks(false), "Init hooks for 2-Jet Co-op run");
    CHECK(machine_init(rom, false, false), "Init machine for 2-Jet Co-op run A");

    SkyburnerCoopState paused_snap = {0};
    bool has_paused_snap = false;
    bool verified_pause_freeze = false;
    bool saw_bank_pose = false;
    bool verified_composite_active = false;
    size_t fb_bytes = (size_t)NES_PPU_WIDTH * NES_PPU_HEIGHT * sizeof(uint32_t);
    uint32_t *comp_fb = (uint32_t *)malloc(fb_bytes);
    CHECK(comp_fb != NULL, "Allocate composited framebuffer for 2-Jet check");
    for (uint32_t f = 0; f < 960u; ++f) {
        skyburner_input_apply_frame(&g_sb.input, coop_events, ev_cnt, f);
        CHECK(machine_step_frame(250000u), "2-Jet Co-op frame step must succeed");
        const SkyburnerCoopState *now = coop_get_state();
        if (now->pose > 0u && now->pose <= 8u) {
            saw_bank_pose = true;
        }
        if (f == 860u && comp_fb) {
            coop_composite_framebuffer(machine_framebuffer(), comp_fb);
            uint32_t stock_crc = machine_framebuffer_crc32();
            uint32_t comp_crc = skyburner_crc32((const uint8_t *)comp_fb, fb_bytes);
            CHECK(comp_crc != stock_crc, "2-Jet compositor must draw Wingman F-14 over active gameplay frame");
            verified_composite_active = (comp_crc != stock_crc);
        }
        bool guest_paused = (g_sb.ram[AB_RAM_PAUSE_HUD_FLAG] & 0x80u) != 0u;
        if (f >= 880u && f <= 902u && guest_paused) {
            if (!has_paused_snap) {
                paused_snap = *now;
                has_paused_snap = true;
            } else {
                CHECK(now->x == paused_snap.x && now->y == paused_snap.y &&
                      now->missiles == paused_snap.missiles,
                      "P2 fighter must freeze cleanly when guest game is paused");
                verified_pause_freeze = true;
            }
        }
    }
    CHECK(verified_pause_freeze, "Pause check must observe at least 2 paused gameplay frames");
    CHECK(verified_composite_active, "Active gameplay composite check must execute");

    const SkyburnerCoopState *stA = coop_get_state();
    SkyburnerCoopState stA_copy = *stA;
    uint64_t digestA = machine_state_digest();
    SkyburnerGameplayHud hudA = cheats_read_hud_telemetry();
    CHECK(hudA.in_gameplay && stA->state == SB_P2_ALIVE,
          "P2 jet must enter SB_P2_ALIVE during active After Burner gameplay");
    CHECK(stA->missiles < 70u, "P2 firing B must consume P2 missiles");
    CHECK(saw_bank_pose && stA->pose <= 8u, "P2 steering must update roll/pitch pose");

    /* Confirm pause/HUD swap screen safely suppresses P2 CHR-bank-sensitive compositing */
    if (comp_fb) {
        coop_composite_framebuffer(machine_framebuffer(), comp_fb);
        uint32_t pause_stock_crc = machine_framebuffer_crc32();
        uint32_t pause_comp_crc = skyburner_crc32((const uint8_t *)comp_fb, fb_bytes);
        CHECK(pause_comp_crc == pause_stock_crc,
              "2-Jet compositor must suppress Wingman overlay while pause/HUD CHR bank is active");
        free(comp_fb);
    }

    /* Mid-flight save state round-trip (v3) in 2-Jet mode + Pure/Extended rejection */
    size_t ssz = savestate_serialized_size();
    uint8_t *sbuf = (uint8_t *)malloc(ssz);
    size_t sw = 0;
    CHECK(sbuf != NULL && savestate_save_buffer(sbuf, ssz, &sw) && sw == ssz,
          "Save v3 state during 2-Jet Co-op flight");
    char err[256];
    for (uint32_t f = 960u; f < 1020u; ++f) {
        skyburner_input_apply_frame(&g_sb.input, coop_events, ev_cnt, f);
        CHECK(machine_step_frame(250000u), "2-Jet post-save step");
    }
    uint64_t digest_1020_cont = machine_state_digest();
    CHECK(savestate_load_buffer(sbuf, ssz, err, sizeof(err)), "Load 2-Jet v3 save state");
    for (uint32_t f = 960u; f < 1020u; ++f) {
        skyburner_input_apply_frame(&g_sb.input, coop_events, ev_cnt, f);
        CHECK(machine_step_frame(250000u), "2-Jet post-load step");
    }
    CHECK(machine_state_digest() == digest_1020_cont,
          "2-Jet v3 savestate resume must match continuous 2-Jet execution bit-for-bit");

    /* Pure vs Extended save state guard */
    coop_set_enabled(false);
    CHECK(!savestate_load_buffer(sbuf, ssz, err, sizeof(err)),
          "Pure mode must reject save state recorded in 2-Jet Extended mode");
    free(sbuf);
    machine_shutdown();

    /* Second identical 2-Jet run must match digestA & stA deterministically */
    coop_set_enabled(true);
    coop_set_lives_policy(SB_COOP_LIVES_INDEPENDENT);
    CHECK(machine_init(rom, false, false), "Init machine for 2-Jet Co-op run B");
    for (uint32_t f = 0; f < 960u; ++f) {
        skyburner_input_apply_frame(&g_sb.input, coop_events, ev_cnt, f);
        CHECK(machine_step_frame(250000u), "2-Jet Co-op run B step must succeed");
    }
    const SkyburnerCoopState *stB = coop_get_state();
    CHECK(machine_state_digest() == digestA &&
          memcmp(&stA_copy, stB, sizeof(SkyburnerCoopState)) == 0,
          "2-Jet Co-op simulation must be 100% deterministic across runs");
    machine_shutdown();

    /* Disabling Extended 2-Jet Co-op must restore Pure locked 180-frame stock hashes */
    coop_init();
    cheats_init();
    RunSnapshot pure_after = {0};
    CHECK(run_scenario(rom, 180u, false, NULL, 0, &pure_after, NULL), "Post-coop Pure 180f run");
    CHECK(pure_after.trace_hash == 0x1532E946F441C85CULL &&
          pure_after.mem_hash == 0x5F871E66F745FE3FULL &&
          pure_after.fb_crc32 == 0x7DD215DBu &&
          pure_after.state_digest == 0x7BB9121747BBBD2DULL,
          "Returning to Pure mode must preserve exact bit-for-bit stock parity");
}

static bool wide_region_has_non_black_variance(const uint32_t *fb, int x0, int x1) {
    uint32_t first = fb[100 * SKYBURNER_WIDE_WIDTH + x0];
    bool non_black = false;
    bool varies = false;
    for (int y = 0; y < NES_PPU_HEIGHT; ++y) {
        const uint32_t *row = fb + y * SKYBURNER_WIDE_WIDTH;
        for (int x = x0; x < x1; ++x) {
            uint32_t px = row[x];
            if ((px & 0x00FFFFFFu) != 0u) non_black = true;
            if (px != first) varies = true;
            if (non_black && varies) return true;
        }
    }
    return false;
}

static void test_wide_static_camera_21_9(const SkyburnerRom *rom) {
    cheats_init();
    coop_init();
    wide_playfield_init();
    CHECK(!wide_playfield_is_enabled() && wide_playfield_config_hash() == 0u && cheats_config_hash() == 0u,
          "21:9 Static Camera must default OFF in Pure mode with hash=0");

    CHECK(skyburner_game_register_hooks(false), "Init hooks for 21:9 static camera test");
    CHECK(wide_playfield_set_enabled(true), "Enable 21:9 static camera mode");
    CHECK(wide_playfield_is_enabled() && wide_playfield_config_hash() != 0u && cheats_config_hash() != 0u,
          "21:9 static camera must contribute non-zero config hash when enabled");

    size_t wide_px = (size_t)SKYBURNER_WIDE_WIDTH * NES_PPU_HEIGHT;
    uint32_t *wide_bg = (uint32_t *)calloc(wide_px, sizeof(uint32_t));
    uint32_t *wide_out = (uint32_t *)calloc(wide_px, sizeof(uint32_t));
    CHECK(wide_bg != NULL && wide_out != NULL, "Allocate 560x240 wide test buffers");
    ppu_set_wide_bg_target(wide_bg, wide_playfield_ppu_bg_mode);

    SkyburnerInputEvent wide_events[] = {
        { 160u, 163u, NES_BTN_START, 0u },
        { 220u, 223u, NES_BTN_START, 0u },
        { 780u, 885u, NES_BTN_LEFT | NES_BTN_A, 0u },
        { 886u, 1100u, NES_BTN_RIGHT | NES_BTN_B, 0u },
    };
    size_t wide_ev_cnt = sizeof(wide_events) / sizeof(wide_events[0]);

    CHECK(machine_init(rom, false, false), "Init machine for 21:9 static camera flight");
    bool saw_active = false;
    bool camera_static_ok = true;
    int16_t min_gx = 999;
    int16_t max_gx = -999;
    bool checked_wide_composite = false;

    for (uint32_t f = 0; f < 900u; ++f) {
        skyburner_input_apply_frame(&g_sb.input, wide_events, wide_ev_cnt, f);
        CHECK(machine_step_frame(250000u), "21:9 static camera frame step");
        const SkyburnerWidePlayfieldState *wst = wide_playfield_get_state();
        if (wst->active_flight) {
            saw_active = true;
            if (g_sb.ram[AB_RAM_ANGLE_STATE] != 0u ||
                g_sb.ram[0x00E8u] != 0x68u ||
                g_sb.ram[0x00FCu] != 0x68u ||
                g_sb.ram[0x00FDu] != 0u) {
                camera_static_ok = false;
            }
            if (wst->p1_gx < min_gx) min_gx = wst->p1_gx;
            if (wst->p1_gx > max_gx) max_gx = wst->p1_gx;
            if (!checked_wide_composite && f >= 860u && wide_bg && wide_out) {
                wide_playfield_composite_560x240(wide_bg, machine_framebuffer(), wide_out);
                CHECK(wide_region_has_non_black_variance(wide_out, 0, SKYBURNER_WIDE_OFFSET_X) &&
                      wide_region_has_non_black_variance(wide_out, SKYBURNER_WIDE_OFFSET_X,
                                                         SKYBURNER_WIDE_OFFSET_X + NES_PPU_WIDTH) &&
                      wide_region_has_non_black_variance(wide_out, SKYBURNER_WIDE_OFFSET_X + NES_PPU_WIDTH,
                                                         SKYBURNER_WIDE_WIDTH),
                      "560x240 wide composite must render non-black varied imagery across all thirds");
                checked_wide_composite = true;
            }
        }
    }

    /* Mid-flight v4 savestate round-trip at frame 900 before continuing to 1100 */
    size_t ssz = savestate_serialized_size();
    uint8_t *sbuf = (uint8_t *)malloc(ssz);
    size_t sw = 0;
    CHECK(sbuf != NULL && savestate_save_buffer(sbuf, ssz, &sw) && sw == ssz,
          "Save v4 state during 21:9 static-camera flight");

    for (uint32_t f = 900u; f < 1100u; ++f) {
        skyburner_input_apply_frame(&g_sb.input, wide_events, wide_ev_cnt, f);
        CHECK(machine_step_frame(250000u), "Continue 21:9 static camera flight after save");
        const SkyburnerWidePlayfieldState *wst = wide_playfield_get_state();
        if (wst->active_flight) {
            if (g_sb.ram[AB_RAM_ANGLE_STATE] != 0u ||
                g_sb.ram[0x00E8u] != 0x68u ||
                g_sb.ram[0x00FCu] != 0x68u ||
                g_sb.ram[0x00FDu] != 0u) {
                camera_static_ok = false;
            }
            if (wst->p1_gx < min_gx) min_gx = wst->p1_gx;
            if (wst->p1_gx > max_gx) max_gx = wst->p1_gx;
        }
    }
    uint64_t digest_1100_cont = machine_state_digest();

    char err[256];
    CHECK(savestate_load_buffer(sbuf, ssz, err, sizeof(err)), "Load 21:9 v4 savestate");
    for (uint32_t f = 900u; f < 1100u; ++f) {
        skyburner_input_apply_frame(&g_sb.input, wide_events, wide_ev_cnt, f);
        CHECK(machine_step_frame(250000u), "Replay 21:9 static camera after v4 load");
    }
    CHECK(machine_state_digest() == digest_1100_cont,
          "21:9 v4 savestate resume must match continuous execution bit-for-bit");

    /* Pure mode must reject 21:9 static-camera save state */
    wide_playfield_set_enabled(false);
    CHECK(!savestate_load_buffer(sbuf, ssz, err, sizeof(err)),
          "Pure mode must reject v4 save state recorded in 21:9 Static Camera mode");
    free(sbuf);

    CycHookStats hs = {0};
    cyc_hooks_stats(-1, &hs);
    CHECK(saw_active && checked_wide_composite && camera_static_ok &&
          hs.fired > 0u && hs.mismatched == 0u,
          "21:9 static camera must activate in combat, hold camera static ($D0=0, $E8=$FC=$68, $FD=0), and fire 0xD9F0 cleanly");
    CHECK(min_gx < -20 && max_gx > 275,
          "21:9 P1 fighter must traverse both expanded wings beyond stock [0..255] bounds");
    machine_shutdown();

    /* Stage 9 Canyon must safely keep wide active_flight OFF and preserve canyon invuln */
    wide_playfield_init();
    cheats_init();
    CHECK(wide_playfield_set_enabled(true) && cheats_set_start_stage(9u) && cheats_set_invulnerable(true),
          "Configure Stage 9 canyon check alongside 21:9 static camera");
    CHECK(machine_init(rom, false, false), "Init Stage 9 canyon with wide_playfield enabled");
    for (uint32_t f = 0; f < 320u; ++f) {
        skyburner_input_apply_frame(&g_sb.input, wide_events, 2u, f);
        CHECK(machine_step_frame(250000u), "Step Stage 9 canyon frame");
        CHECK(!wide_playfield_is_active_flight(),
              "Canyon stage must keep wide active_flight OFF");
    }
    SkyburnerGameplayHud s9_hud = cheats_read_hud_telemetry();
    CHECK(s9_hud.in_gameplay && s9_hud.stage_num == 9u && s9_hud.lives == 3u,
          "Stage 9 canyon must run cleanly with 3 lives while wide mode is enabled");
    machine_shutdown();

    ppu_set_wide_bg_target(NULL, NULL);
    free(wide_bg);
    free(wide_out);

    /* Confirm Pure 180-frame stock parity is completely restored after disabling wide mode */
    wide_playfield_init();
    coop_init();
    cheats_init();
    RunSnapshot pure_after = {0};
    CHECK(run_scenario(rom, 180u, false, NULL, 0, &pure_after, NULL), "Post-wide Pure 180f stock run");
    CHECK(pure_after.trace_hash == 0x1532E946F441C85CULL &&
          pure_after.mem_hash == 0x5F871E66F745FE3FULL &&
          pure_after.fb_crc32 == 0x7DD215DBu &&
          pure_after.state_digest == 0x7BB9121747BBBD2DULL,
          "Disabling 21:9 static camera must preserve exact bit-for-bit stock parity");
}

int main(int argc, char **argv) {
    const char *rom_dir = "../rom";
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--rom_dir") == 0 && i + 1 < argc) {
            rom_dir = argv[++i];
        }
    }

    test_rom_identity_guard(rom_dir);
    test_controller_system();
    test_input_config_remapping_and_persistence();
    test_host_config_persistence();

    char jp_path[512];
    char err[512];
    snprintf(jp_path, sizeof(jp_path), "%s/After Burner (Japan) (En).nes", rom_dir);
    SkyburnerRom rom;
    if (skyburner_rom_load(jp_path, false, &rom, err, sizeof(err))) {
        test_boot_determinism_ppu_apu_and_hooks(&rom);
        test_input_vector_gameplay(&rom);
        test_savestate_transactional_and_roundtrip(&rom);
        test_replay_system_and_desync_detection(&rom);
        test_rewind_ring_buffer_and_determinism(&rom);
        test_cheats_and_afterburner_mods(&rom);
        test_multistage_coverage_and_canyon_invuln(&rom);
        test_menu_state_and_savestate_thumbnails(&rom);
        test_rollback_netplay_determinism_and_handshake(&rom);
        test_coop_2jets_extended_mode(&rom);
        test_wide_static_camera_21_9(&rom);
        skyburner_rom_free(&rom);
    } else {
        fprintf(stderr, "FAIL: could not load Japan ROM for boot tests: %s\n", err);
        g_failures++;
    }

    if (g_failures == 0) {
        printf("ALL SKYBURNER TESTS PASSED\n");
        return 0;
    }
    fprintf(stderr, "SKYBURNER TESTS FAILED (%d failures)\n", g_failures);
    return 1;
}
