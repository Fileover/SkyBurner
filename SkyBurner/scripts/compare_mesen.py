#!/usr/bin/env python3
"""Cross-validate SkyBurner against Mesen 2.2.1 headless reference."""

import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile

EXPECTED_ROM_SHA256 = "39ebf799007a0aee2c73c664026c711dc7f78c17f108962b9aef834dd69e0f50"


def load_jsonl(path):
    rows = []
    with open(path, "r", encoding="utf-8") as fp:
        for line in fp:
            line = line.strip()
            if line:
                rows.append(json.loads(line))
    return rows


def diff_binary_bytes(a, b):
    if a == b:
        return 0, []
    diffs = []
    n = min(len(a), len(b))
    count = 0
    for i in range(n):
        if a[i] != b[i]:
            count += 1
            if len(diffs) < 12:
                diffs.append(f"0x{i:04X}: sky=0x{a[i]:02X} mesen=0x{b[i]:02X}")
    count += abs(len(a) - len(b))
    return count, diffs


def diff_framebuffer_pixels(a, b):
    if a == b:
        return 0, []
    px_count = min(len(a), len(b)) // 4
    diffs = []
    count = 0
    for i in range(px_count):
        off = i * 4
        if a[off:off + 4] != b[off:off + 4]:
            count += 1
            if len(diffs) < 6:
                sa = int.from_bytes(a[off:off + 4], "little")
                sb = int.from_bytes(b[off:off + 4], "little")
                x = i % 256
                y = i // 256
                diffs.append(f"({x},{y}): sky=0x{sa:08X} mesen=0x{sb:08X}")
    if len(a) != len(b):
        count += abs(len(a) - len(b)) // 4 + 1
    return count, diffs


def apu_core_signature(apu):
    return (
        (apu["sq1"][0], apu["sq1"][1], apu["sq1"][3], apu["sq1"][4]),
        (apu["sq2"][0], apu["sq2"][1], apu["sq2"][3], apu["sq2"][4]),
        tuple(apu["tri"][:4]),
        tuple(apu["noi"][:5]),
        tuple(apu["dmc"][:5]),
        tuple(apu["fc"][:3]),
    )


def apu_regs_signature(apu):
    return (
        tuple(apu["sq1"][:5]),
        tuple(apu["sq2"][:5]),
        tuple(apu["tri"][:4]),
        tuple(apu["noi"][:5]),
        tuple(apu["dmc"][:5]),
        tuple(apu["fc"][:3]),
    )


def apu_dyn_signature(apu):
    return (
        apu["sq1"][5],
        apu["sq2"][5],
        apu["tri"][4],
        apu["noi"][5],
        tuple(apu["dmc"][5:7]),
    )


def format_apu_brief(apu):
    return (
        f"sq1={apu['sq1']} sq2={apu['sq2']} tri={apu['tri']} "
        f"noi={apu['noi']} dmc={apu['dmc']} fc={apu['fc']}"
    )


def parse_mesen_stdout(stdout_text):
    rows = []
    bins = {}
    for line in stdout_text.splitlines():
        line = line.strip()
        if line.startswith("SB_JSON:"):
            rows.append(json.loads(line[len("SB_JSON:"):]))
        elif line.startswith("SB_BIN:"):
            rest = line[len("SB_BIN:"):]
            k, v = rest.split("=", 1)
            bins[k] = bytes.fromhex(v)
    return rows, bins


def build_lua_script(lua_template_path, frames, input_events, start_stage=0):
    tmpl = open(lua_template_path, "r", encoding="utf-8").read()
    ev_lua = []
    for s, e, p1, p2 in input_events:
        ev_lua.append(f'{{ s = {s}, e = {e}, p1 = "{p1}", p2 = "{p2}" }}')
    header = (
        "SKYBURNER_CFG = {\n"
        f"  frames = {frames},\n"
        f"  start_stage = {start_stage},\n"
        "  events = {\n    " + ",\n    ".join(ev_lua) + "\n  }\n"
        "}\n"
    )
    return header + tmpl


def run_scenario(name, frames, input_events, args, workdir, start_stage=0):
    scen_dir = os.path.join(workdir, name)
    sky_dir = os.path.join(scen_dir, "sky")
    os.makedirs(sky_dir, exist_ok=True)

    input_file = ""
    if input_events:
        input_file = os.path.join(scen_dir, "input.txt")
        with open(input_file, "w", encoding="ascii") as fp:
            for s, e, p1, p2 in input_events:
                fp.write(f"{s} {e} {p1} {p2}\n")

    sky_jsonl = os.path.join(scen_dir, "sky.jsonl")
    sky_cmd = [
        args.skyburner,
        "--rom", args.rom,
        "--headless",
        "--frames", str(frames),
        "--observe-line", str(args.observe_line),
        "--dump-frames", sky_jsonl,
        "--dump-final-dir", sky_dir,
    ]
    if start_stage > 0:
        sky_cmd.extend(["--start-stage", str(start_stage)])
    if input_file:
        sky_cmd.extend(["--input", input_file])

    sky_res = subprocess.run(sky_cmd, capture_output=True, text=True, timeout=60)
    if sky_res.returncode != 0:
        print(f"[{name}] ERROR running skyburner: exit={sky_res.returncode}\n{sky_res.stderr}")
        return False

    lua_script_path = os.path.join(scen_dir, "run_mesen.lua")
    with open(lua_script_path, "w", encoding="ascii") as fp:
        fp.write(build_lua_script(args.lua, frames, input_events, start_stage=start_stage))

    mes_cmd = [
        args.mesen,
        "--testRunner", lua_script_path, args.rom,
        "--enableStdout", "--doNotSaveSettings",
    ]
    try:
        mes_res = subprocess.run(mes_cmd, capture_output=True, text=True, timeout=60)
    except subprocess.TimeoutExpired:
        subprocess.run(["taskkill", "/F", "/IM", "Mesen.exe"], capture_output=True)
        print(f"[{name}] ERROR: Mesen --testRunner timed out after 60s")
        return False
    if mes_res.returncode != 0:
        print(f"[{name}] ERROR running Mesen: exit={mes_res.returncode}\n{mes_res.stdout}\n{mes_res.stderr}")
        return False

    sky_rows = load_jsonl(sky_jsonl)
    mes_rows, mes_bins = parse_mesen_stdout(mes_res.stdout)
    if len(sky_rows) != frames or len(mes_rows) != frames:
        print(f"[{name}] ERROR: frame count mismatch sky={len(sky_rows)} mesen={len(mes_rows)} expected={frames}")
        return False

    ram_matches = 0
    oam_matches = 0
    ciram_matches = 0
    pal_matches = 0
    pal_post_init_matches = 0
    fb_matches = 0
    fb_post_init_matches = 0
    apu_core_matches = 0
    apu_full_matches = 0
    apu_full_post_boot_matches = 0
    apu_dyn_matches = 0
    zpf9_matches = 0
    first_ram_diff = None
    first_oam_diff = None
    first_ciram_diff = None
    first_pal_post_diff = None
    first_fb_post_diff = None
    first_apu_core_diff = None
    first_apu_full_post_diff = None

    for s, m in zip(sky_rows, mes_rows):
        if s["ram_crc32"] == m["ram_crc32"]:
            ram_matches += 1
        elif first_ram_diff is None:
            first_ram_diff = (s, m)

        if s["oam_crc32"] == m["oam_crc32"]:
            oam_matches += 1
        elif first_oam_diff is None:
            first_oam_diff = (s, m)

        if s["ciram_crc32"] == m["ciram_crc32"]:
            ciram_matches += 1
        elif first_ciram_diff is None:
            first_ciram_diff = (s, m)

        if s["pal_crc32"] == m["pal_crc32"]:
            pal_matches += 1
            if s["frame"] >= 7:
                pal_post_init_matches += 1
        elif s["frame"] >= 7 and first_pal_post_diff is None:
            first_pal_post_diff = (s, m)

        if s["fb_crc32"] == m["fb_crc32"]:
            fb_matches += 1
            if s["frame"] >= 7:
                fb_post_init_matches += 1
        elif s["frame"] >= 7 and first_fb_post_diff is None:
            first_fb_post_diff = (s, m)

        if apu_core_signature(s["apu"]) == apu_core_signature(m["apu"]):
            apu_core_matches += 1
        elif first_apu_core_diff is None:
            first_apu_core_diff = (s, m)

        if apu_regs_signature(s["apu"]) == apu_regs_signature(m["apu"]):
            apu_full_matches += 1
            if s["frame"] < 9 or s["frame"] > 14:
                apu_full_post_boot_matches += 1
        elif (s["frame"] < 9 or s["frame"] > 14) and first_apu_full_post_diff is None:
            first_apu_full_post_diff = (s, m)

        if apu_dyn_signature(s["apu"]) == apu_dyn_signature(m["apu"]):
            apu_dyn_matches += 1

        if s["zp_f9"] == m["zp_f9"]:
            zpf9_matches += 1

    expected_apu_sweep = sum(1 for f in range(1, frames + 1) if f < 9 or f > 14)
    stage_label = f", start_stage={start_stage}" if start_stage > 0 else ""
    print(f"=== Scenario: {name} ({frames} frames, observe_line={args.observe_line}{stage_label}) ===")
    print("  Per-frame CRC32 / state matches:")
    print(f"    Internal RAM ($0000-$07FF): {ram_matches}/{frames}")
    print(f"    OAM Sprite RAM (256B)     : {oam_matches}/{frames}")
    print(f"    CIRAM Nametables (2KiB)   : {ciram_matches}/{frames}")
    print(f"    Palette RAM (frames 7..N) : {pal_post_init_matches}/{max(0, frames - 6)} (total {pal_matches}/{frames})")
    print(f"    Framebuffer 256x240 (7..N): {fb_post_init_matches}/{max(0, frames - 6)} (total {fb_matches}/{frames})")
    print(f"    APU 5-Ch Core Regs (1..N) : {apu_core_matches}/{frames}")
    print(f"    APU Full+Sweep (excl 9-14): {apu_full_post_boot_matches}/{expected_apu_sweep} (total {apu_full_matches}/{frames}, dyn {apu_dyn_matches}/{frames})")
    print(f"    ZP[$F9] NMI Counter       : {zpf9_matches}/{frames}")

    for label, pair in [
        ("RAM", first_ram_diff),
        ("OAM", first_oam_diff),
        ("CIRAM", first_ciram_diff),
        ("PAL>=7", first_pal_post_diff),
        ("FB>=7", first_fb_post_diff),
    ]:
        if pair is not None:
            s, m = pair
            if label.startswith("PAL"):
                key = "pal_crc32"
            elif label.startswith("FB"):
                key = "fb_crc32"
            else:
                key = label.lower() + "_crc32"
            print(f"  First {label} diff at frame {s['frame']}: "
                  f"sky(crc={s[key]} f9={s['zp_f9']} e0={s['zp_e0_e7']} fc={s['zp_fc_ff']} f5={s['zp_f5_f8']}) vs "
                  f"mesen(crc={m[key]} f9={m['zp_f9']} e0={m['zp_e0_e7']} fc={m['zp_fc_ff']} f5={m['zp_f5_f8']})")

    for label, pair in [
        ("APU core", first_apu_core_diff),
        ("APU full(excl 9-14)", first_apu_full_post_diff),
    ]:
        if pair is not None:
            s, m = pair
            print(f"  First {label} diff at frame {s['frame']}:")
            print(f"    sky  : {format_apu_brief(s['apu'])}")
            print(f"    mesen: {format_apu_brief(m['apu'])}")

    final_ok = True
    print("  Final frame byte/pixel diff:")
    for key, fname in [("ram", "ram.bin"), ("oam", "oam.bin"), ("ciram", "ciram.bin"), ("palette", "palette.bin")]:
        sky_bytes = open(os.path.join(sky_dir, fname), "rb").read()
        mes_bytes = mes_bins.get(key, b"")
        cnt, sample = diff_binary_bytes(sky_bytes, mes_bytes)
        print(f"    {fname:<12}: {cnt} byte diffs" + (f" -> {sample[:6]}" if sample else " (EXACT MATCH)"))
        if cnt != 0:
            final_ok = False

    sky_fb = open(os.path.join(sky_dir, "fb.bin"), "rb").read()
    mes_fb = mes_bins.get("fb", b"")
    fb_cnt, fb_sample = diff_framebuffer_pixels(sky_fb, mes_fb)
    print(f"    {'fb.bin':<12}: {fb_cnt} pixel diffs" + (f" -> {fb_sample[:6]}" if fb_sample else " (EXACT PIXEL MATCH)"))
    if fb_cnt != 0:
        final_ok = False

    if args.strict:
        return (ram_matches == frames and oam_matches == frames and
                ciram_matches == frames and pal_matches == frames and
                fb_matches == frames and apu_full_matches == frames and final_ok)

    if args.verify:
        expected_pal_post = max(0, frames - 6)
        ok_verify = (oam_matches == frames and
                     ciram_matches == frames and
                     zpf9_matches == frames and
                     pal_post_init_matches == expected_pal_post and
                     fb_post_init_matches == expected_pal_post and
                     apu_core_matches == frames and
                     apu_full_post_boot_matches == expected_apu_sweep and
                     final_ok)
        if not ok_verify:
            print(f"[{name}] VERIFY FAILED!")
        return ok_verify

    return True


def main():
    script_dir = os.path.dirname(os.path.abspath(__file__))
    skyburner_dir = os.path.dirname(script_dir)
    repo_root = os.path.dirname(skyburner_dir)

    parser = argparse.ArgumentParser(description="Compare SkyBurner against Mesen 2.2.1")
    parser.add_argument("--skyburner", default=os.path.join(skyburner_dir, "build", "skyburner.exe"))
    parser.add_argument("--mesen", default=os.path.join(repo_root, "Mesen", "Mesen.exe"))
    parser.add_argument("--rom", default=os.path.join(repo_root, "rom", "After Burner (Japan) (En).nes"))
    parser.add_argument("--lua", default=os.path.join(script_dir, "mesen_dump.lua"))
    parser.add_argument("--observe-line", type=int, default=240)
    parser.add_argument("--quick", action="store_true",
                        help="Run only idle_180 and gameplay_480")
    parser.add_argument("--verify", action="store_true",
                        help="Require 100%% final RAM/OAM/CIRAM/Palette byte match and 100%% OAM/CIRAM/ZPF9/PAL>=7 frame match")
    parser.add_argument("--strict", action="store_true",
                        help="Require 100%% RAM/OAM/CIRAM/Palette match across all frames including pre-init palette & stack")
    args = parser.parse_args()

    rom_bytes = open(args.rom, "rb").read()
    sha = hashlib.sha256(rom_bytes).hexdigest()
    if sha != EXPECTED_ROM_SHA256:
        print(f"ERROR: ROM SHA-256 mismatch: {sha} != {EXPECTED_ROM_SHA256}")
        return 1

    print(f"Reference ROM SHA-256: {sha}")
    print(f"Mesen executable     : {args.mesen}")
    print(f"SkyBurner executable : {args.skyburner}")

    workdir = tempfile.mkdtemp(prefix="skyburner_mesen_")
    try:
        scenarios = [
            ("idle_180", 180, [], 0),
            (
                "gameplay_480",
                480,
                [
                    (50, 55, "START", "NONE"),
                    (90, 95, "START", "NONE"),
                    (130, 135, "START", "NONE"),
                    (150, 220, "RIGHT|A", "NONE"),
                    (221, 300, "LEFT|B", "NONE"),
                    (301, 390, "UP|A|B", "NONE"),
                    (391, 470, "DOWN|RIGHT|A", "NONE"),
                ],
                0,
            ),
        ]
        if not args.quick:
            scenarios.extend([
                (
                    "stock_takeoff_and_flight_900",
                    900,
                    [
                        (160, 163, "START", "NONE"),
                        (220, 223, "START", "NONE"),
                        (720, 760, "RIGHT|A", "NONE"),
                        (780, 782, "B", "NONE"),
                        (810, 812, "SELECT", "NONE"),
                        (850, 852, "SELECT", "NONE"),
                    ],
                    0,
                ),
                (
                    "stage4_refuel_480",
                    480,
                    [
                        (160, 163, "START", "NONE"),
                        (220, 223, "START", "NONE"),
                        (300, 420, "RIGHT|UP", "NONE"),
                    ],
                    4,
                ),
                (
                    "stage9_canyon_480",
                    480,
                    [
                        (160, 163, "START", "NONE"),
                        (220, 223, "START", "NONE"),
                        (300, 420, "LEFT|DOWN|A", "NONE"),
                    ],
                    9,
                ),
            ])

        all_ok = True
        for name, frames, evs, stg in scenarios:
            if not run_scenario(name, frames, evs, args, workdir, start_stage=stg):
                all_ok = False
        return 0 if all_ok else 1
    finally:
        shutil.rmtree(workdir, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
