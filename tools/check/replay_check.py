#!/usr/bin/env python3
"""Run scripted scenes deterministically and compare their pictures and sound, hash for hash.

    tools/check/replay_check.py run --game <wiiparty> --disc <extracted disc> [--save <user folder>]
                                    --out <dir> [--only name,...] [--times n]
    tools/check/replay_check.py compare <hashes or dir> <hashes or dir>

`run` plays each scene in replay_scenes.json (beside this script) with
PARTY_REPLAY=1 (docs/runtime.md: guest time, as fast as the host runs it, the
scripted input sampled by retrace), from a fresh copy of --save (a user folder
whose save has the players the scenes expect; it is only read), --offscreen,
with PARTY_PICTURE_HASHES: every frame's picture and every retrace's sound,
hashed. Each scene ends at its retrace count. Without --save (or given an
empty folder) the save is made first, by the game's own first start: the
safety screen, then "New save data has been created", whose OK is pressed
(first_save; minigame_sweep.py does the same). The hashes go to
<out>/<scene>.txt, sorted; with --times 2 the scene runs twice and the two
must match (the mode's own check). It prints each run's time and CPU time.

`compare` checks two such files (or two --out folders, scene by scene): the
same build twice, or a build before and after a change that must not change
what the game does (the recompiler's register syncs, shared functions). It
names the first retrace where they part, and how many lines differ.
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent


def load_scenes(only: str | None) -> dict:
    scenes = json.loads((HERE / "replay_scenes.json").read_text(encoding="utf-8"))
    scenes = {k: v for k, v in scenes.items() if not k.startswith("_")}
    if only:
        names = only.split(",")
        missing = [n for n in names if n not in scenes]
        if missing:
            sys.exit(f"no scene called {', '.join(missing)} (scenes: {', '.join(scenes)})")
        scenes = {n: scenes[n] for n in names}
    return scenes


def read_hashes(path: Path) -> list[str]:
    return sorted(line.rstrip("\n") for line in path.read_text(encoding="utf-8").splitlines() if line.strip())


def compare_lines(a: list[str], b: list[str]) -> tuple[bool, str]:
    if a == b:
        pictures = sum(1 for line in a if " picture " in line)
        return True, f"identical: {pictures} pictures, {len(a) - pictures} sound lines"
    first = next((i for i, (x, y) in enumerate(zip(a, b)) if x != y), min(len(a), len(b)))
    at = (a[first] if first < len(a) else b[first]).split()[0]
    differ = len(set(a) ^ set(b))
    return False, f"they part at retrace {int(at)} ({differ} lines differ; {len(a)} and {len(b)} lines)"


def cpu_seconds(proc: subprocess.Popen) -> float:
    """The child's CPU time once it has exited (user + system)."""
    if os.name == "nt":
        import ctypes
        from ctypes import wintypes

        k32 = ctypes.windll.kernel32
        k32.GetProcessTimes.argtypes = [wintypes.HANDLE] + [ctypes.POINTER(wintypes.FILETIME)] * 4
        times = [wintypes.FILETIME() for _ in range(4)]
        if not k32.GetProcessTimes(wintypes.HANDLE(int(proc._handle)), *[ctypes.byref(t) for t in times]):  # type: ignore[attr-defined]
            return -1.0
        to_s = lambda t: ((t.dwHighDateTime << 32) | t.dwLowDateTime) / 1e7
        return to_s(times[2]) + to_s(times[3])
    return -1.0  # (POSIX: run() reads it from os.wait4 instead)


# The game's first start in an empty data folder, under PARTY_REPLAY: the safety screen, then "New save
# data has been created" over a black screen, its OK waiting for a press (from about 23 s of
# game time). The pointer is on OK and A pressed a few times over the dialog; the run ends at the title
# screen, the save written, as the scenes expect to start from (with their own title screen).
FIRST_OK_AT = 25
FIRST_START = {
    "retraces": 60 * (FIRST_OK_AT + 10),
    "input": ",".join(f"A@{FIRST_OK_AT + k}" for k in range(0, 6, 2)),
    "pointer": f"0,-0.4;0,-0.4@{FIRST_OK_AT - 2}",
}


def first_save(game: str, disc: str, into: Path, log: Path) -> None:
    """A user folder with the game's save in it, made by the game's own first start (FIRST_START)."""
    into.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ)
    env.update({
        "PARTY_SAVE_DIR": str(into),
        "PARTY_REPLAY": "1",
        "PARTY_REPLAY_RETRACES": str(FIRST_START["retraces"]),
        "PARTY_INPUT": FIRST_START["input"],
        "PARTY_POINTER": FIRST_START["pointer"],
    })
    for name in ("PARTY_PICTURE_HASHES", "PARTY_DUMP", "PARTY_WAV"):
        env.pop(name, None)
    with open(log, "wb") as lf:
        code = subprocess.run([game, "--offscreen", disc], env=env, stdout=lf, stderr=subprocess.STDOUT).returncode
    title = into / "nand" / "title"
    if code != 0 or not title.is_dir() or not any(f.is_file() for f in title.rglob("*")):
        sys.exit(f"the game's first start made no save in {into} (exit {code}; its log: {log})")


def prepared_save(game: str, disc: str, save: str | None, scratch: Path, out: Path) -> Path:
    """--save as given; or, none given (or an empty folder), one made by the game's first start in scratch."""
    if save and any(Path(save).iterdir()):
        return Path(save)
    if save is None or Path(save).is_dir():
        made = scratch / "first-save"
        first_save(game, disc, made, out / "first-save.log")
        print(f"made a save by the game's first start (its log: {out / 'first-save.log'})")
        return made
    sys.exit(f"--save {save}: no such folder")


def run_scene(args, name: str, scene: dict, out: Path) -> tuple[Path, float, float]:
    with tempfile.TemporaryDirectory(prefix="replay-") as tmp:
        save = Path(tmp) / "save"
        shutil.copytree(args.save, save, ignore=shutil.ignore_patterns("*.log", "*.lock"))
        raw = Path(tmp) / "hashes.raw"
        env = dict(os.environ)
        env.update({
            "PARTY_SAVE_DIR": str(save),
            "PARTY_REPLAY": "1",
            "PARTY_REPLAY_RETRACES": str(scene["retraces"]),
            "PARTY_PICTURE_HASHES": str(raw),
            "PARTY_INPUT": scene.get("input", ""),
            "PARTY_POINTER": scene.get("pointer", "0,0"),
        })
        env.update(scene.get("env", {}))
        log = out / f"{name}.log"
        start = time.monotonic()
        with open(log, "wb") as lf:
            proc = subprocess.Popen([args.game, "--offscreen", args.disc], env=env, stdout=lf, stderr=subprocess.STDOUT)
            if os.name == "nt":
                code = proc.wait()
                cpu = cpu_seconds(proc)
            else:
                _, status, usage = os.wait4(proc.pid, 0)
                proc.returncode = code = os.waitstatus_to_exitcode(status)
                cpu = usage.ru_utime + usage.ru_stime
        wall = time.monotonic() - start
        if code != 0:
            sys.exit(f"{name}: the game exited with {code} (its log: {log})")
        target = out / f"{name}.txt"
        target.write_text("\n".join(read_hashes(raw)) + "\n", encoding="utf-8")
        return target, wall, cpu


def cmd_run(args) -> int:
    if args.times < 1:
        sys.exit(f"--times {args.times}: at least 1 (2 or more compares the runs)")
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    if args.save is not None and not Path(args.save).is_dir():
        sys.exit(f"--save {args.save}: no such folder")
    scenes = load_scenes(args.only)
    scratch = tempfile.TemporaryDirectory(prefix="replay-save-")
    args.save = str(prepared_save(args.game, args.disc, args.save, Path(scratch.name), out))
    failed = False
    for name, scene in scenes.items():
        runs = []
        for n in range(args.times):
            path, wall, cpu = run_scene(args, name, scene, out)
            if args.times > 1:
                keep = out / f"{name}.run{n + 1}.txt"
                path.replace(keep)
                path = keep
            runs.append(path)
            print(f"{name}: {scene['retraces']} retraces in {wall:.1f} s, CPU {cpu:.1f} s -> {path}")
        for other in runs[1:]:
            same, text = compare_lines(read_hashes(runs[0]), read_hashes(other))
            print(f"{name}: run 1 and {other.name}: {text}")
            failed |= not same
        if args.times > 1:
            shutil.copyfile(runs[0], out / f"{name}.txt")
    return 1 if failed else 0


def cmd_compare(args) -> int:
    a, b = Path(args.a), Path(args.b)
    pairs = []
    if a.is_dir() and b.is_dir():
        for f in sorted(a.glob("*.txt")):
            if ".run" not in f.name and (b / f.name).exists():
                pairs.append((f.stem, f, b / f.name))
        if not pairs:
            sys.exit("no scene's hashes in both folders")
    elif a.is_dir() or b.is_dir():
        sys.exit(f"compare two hash files or two --out folders, not one of each ({a}, {b})")
    else:
        for f in (a, b):
            if not f.is_file():
                sys.exit(f"no hashes at {f}")
        pairs.append((a.name, a, b))
    failed = False
    for name, x, y in pairs:
        same, text = compare_lines(read_hashes(x), read_hashes(y))
        print(f"{name}: {text}")
        failed |= not same
    return 1 if failed else 0


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("run")
    r.add_argument("--game", required=True)
    r.add_argument("--disc", required=True)
    r.add_argument("--save", help="a user folder with the game's save (default: one made by the game's first start)")
    r.add_argument("--out", required=True)
    r.add_argument("--only")
    r.add_argument("--times", type=int, default=1)
    c = sub.add_parser("compare")
    c.add_argument("a")
    c.add_argument("b")
    args = p.parse_args()
    return cmd_run(args) if args.cmd == "run" else cmd_compare(args)


if __name__ == "__main__":
    sys.exit(main())
