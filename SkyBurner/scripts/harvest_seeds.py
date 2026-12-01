#!/usr/bin/env python3
"""Harvest real execution seeds across all 24 After Burner stages, ending, demo, and game over."""

import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor, as_completed
import os
import re
import shutil
import subprocess
import sys
import tempfile


def parse_seed_key(line):
    parts = line.strip().split(":")
    if len(parts) != 3 or parts[0] != "4k":
        raise ValueError(f"Malformed seed line: {line!r}")
    return (int(parts[1], 16), int(parts[2], 16))


def load_seeds(path):
    seeds = set()
    if not os.path.exists(path):
        return seeds
    with open(path, "r", encoding="utf-8") as fp:
        for line in fp:
            s = line.strip()
            if s and not s.startswith("#"):
                seeds.add(s)
    return seeds


def extract_stats(stdout_text):
    native = interp = stage = lives = score = 0
    m = re.search(r"Dispatch\s*:\s*native=(\d+)\s+interp=(\d+)", stdout_text)
    if m:
        native, interp = int(m.group(1)), int(m.group(2))
    m2 = re.search(r"After Burner HUD\s*:.*stage=(\d+)\s+lives=(\d+)\s+missiles=\d+\s+score=(\d+)", stdout_text)
    if m2:
        stage, lives, score = int(m2.group(1)), int(m2.group(2)), int(m2.group(3))
    return native, interp, stage, lives, score


def run_job(job, skyburner, rom, workdir, existing_set):
    name, frames, input_file, extra_args = job
    miss_path = os.path.join(workdir, f"miss_{name}.txt")
    cmd = [
        skyburner,
        "--rom", rom,
        "--headless",
        "--no-trace",
        "--frames", str(frames),
        "--miss-log", miss_path,
    ]
    if input_file:
        cmd.extend(["--input", input_file])
    cmd.extend(extra_args)

    res = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
    if res.returncode != 0:
        raise RuntimeError(f"Job {name} failed (rc={res.returncode}):\n{res.stderr}\n{res.stdout}")

    captured = load_seeds(miss_path)
    added = captured - existing_set
    native, interp, stage, lives, score = extract_stats(res.stdout)
    return {
        "name": name,
        "frames": frames,
        "captured": captured,
        "new_count": len(added),
        "native": native,
        "interp": interp,
        "stage": stage,
        "lives": lives,
        "score": score,
    }


def main():
    script_dir = os.path.dirname(os.path.abspath(__file__))
    skyburner_dir = os.path.dirname(script_dir)
    repo_root = os.path.dirname(skyburner_dir)

    parser = argparse.ArgumentParser(description="Harvest After Burner cycle seeds across all 24 stages")
    parser.add_argument("--skyburner", default=os.path.join(skyburner_dir, "build", "skyburner.exe"))
    parser.add_argument("--rom", default=os.path.join(repo_root, "rom", "After Burner (Japan) (En).nes"))
    parser.add_argument("--seeds", default=os.path.join(skyburner_dir, "src", "recomp", "skyburner_seeds.txt"))
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--dry-run", action="store_true", help="Do not modify skyburner_seeds.txt")
    parser.add_argument("--verify", action="store_true",
                        help="Probe representative stages/demo/gameover without modifying seeds")
    args = parser.parse_args()

    existing = load_seeds(args.seeds)
    print(f"Existing seeds in {args.seeds}: {len(existing)}")

    workdir = tempfile.mkdtemp(prefix="skyburner_harvest_")
    try:
        play_input = os.path.join(workdir, "play_sweep.txt")
        with open(play_input, "w", encoding="ascii") as fp:
            fp.write("160 163 START NONE\n")
            fp.write("220 223 START NONE\n")
            fp.write("300 380 RIGHT|A NONE\n")
            fp.write("381 460 LEFT|B NONE\n")
            fp.write("461 540 UP|RIGHT|A|B NONE\n")
            fp.write("541 620 DOWN|LEFT|B NONE\n")
            fp.write("630 632 SELECT NONE\n")
            fp.write("670 672 SELECT NONE\n")
            fp.write("700 880 UP|LEFT|A|B NONE\n")
            fp.write("881 1190 DOWN|RIGHT|A|B NONE\n")

        gameover_input = os.path.join(workdir, "gameover.txt")
        with open(gameover_input, "w", encoding="ascii") as fp:
            fp.write("160 163 START NONE\n")
            fp.write("220 223 START NONE\n")
            fp.write("620 622 SELECT NONE\n")
            fp.write("660 662 SELECT NONE\n")
            fp.write("740 820 LEFT|A|B NONE\n")

        jobs = [
            ("idle_demo_2600", 2600, None, []),
            ("gameover_3500", 3500, gameover_input, []),
        ]

        stage_list = [1, 4, 6, 9, 14, 18, 24] if args.verify else list(range(1, 25))
        for stg in stage_list:
            frames = 2200 if stg == 24 else 1200
            jobs.append((
                f"stage_{stg:02d}",
                frames,
                play_input,
                ["--start-stage", str(stg), "--cheat-invuln", "--cheat-missiles"],
            ))

        results = []
        with ThreadPoolExecutor(max_workers=max(1, args.jobs)) as pool:
            futs = [pool.submit(run_job, j, args.skyburner, args.rom, workdir, existing) for j in jobs]
            for fut in as_completed(futs):
                results.append(fut.result())

        results.sort(key=lambda r: r["name"])
        harvested = set()
        for r in results:
            harvested |= r["captured"]
            print(f"  {r['name']:<16} ({r['frames']:4d}f): stg={r['stage']:02d} lives={r['lives']} "
                  f"score={r['score']:6d} | native={r['native']:5d} interp={r['interp']:6d} | "
                  f"misses={len(r['captured']):4d} (new={r['new_count']:4d})")

        merged = existing | harvested
        new_unique = merged - existing
        banks = Counter(s.split(":")[1] for s in merged)

        print(f"\nHarvest summary:")
        print(f"  Previous seeds : {len(existing)}")
        print(f"  Total misses   : {len(harvested)} ({len(new_unique)} new unique seeds)")
        print(f"  Merged total   : {len(merged)} seeds across {len(banks)} 4K banks")
        print("  Per-bank (4K)  :", dict(sorted(banks.items(), key=lambda kv: int(kv[0], 16))))

        if not args.verify and not args.dry_run and len(new_unique) > 0:
            sorted_seeds = sorted(merged, key=parse_seed_key)
            tmp_out = args.seeds + ".tmp"
            with open(tmp_out, "w", encoding="ascii", newline="\n") as fp:
                for s in sorted_seeds:
                    fp.write(s + "\n")
            os.replace(tmp_out, args.seeds)
            print(f"Updated {args.seeds} ({len(sorted_seeds)} sorted seeds written).")
        elif args.verify:
            print("Verify mode: skyburner_seeds.txt left unchanged.")
        elif args.dry_run:
            print("Dry-run mode: skyburner_seeds.txt left unchanged.")
        else:
            print("No new seeds discovered; skyburner_seeds.txt already complete for these runs.")

        return 0
    finally:
        shutil.rmtree(workdir, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
