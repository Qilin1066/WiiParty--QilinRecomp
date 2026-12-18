#!/usr/bin/env python3
"""Play every minigame from Free Play, scripted, and check each one runs to its end.

    tools/check/minigame_sweep.py --game <wiiparty> --disc <extracted disc> [--save <user folder>]
                                  --out <dir> [--jobs n] [--only mg400,mg405,...]

For each tile in minigame_sweep.json (beside this script): from the title
screen, Free Play, the minigame type, the list's page and the tile, then the
buttons of the Derby Dash scene (replay_scenes.json: the instructions, Start,
shaking), with PARTY_REPLAY=1 so every run is the same. A tile whose minigame
points at the Mii icon and presses A after the start, as minigames that first
ask each player to point at their Mii need (the tile's "mii" point where the
icon is elsewhere, null for none), and `extra` adds buttons. A tile marked
"optional" (a place in a list not yet known to hold one) may be empty. A run passes when the module the tile names is linked, and later
unlinked with the instructions' module (inst) linked again: the minigame ran
to its results (a tile marked `"expect": "plays"` only has to link and run).
Without --save (or given an empty folder) the save is made first by the
game's own first start, its "New save data has been created" OK pressed
(replay_check.py's first_save).
--jobs runs that many games at once (each takes about two
threads and 1.5 GB; a tile takes 7 to 9 minutes alone).

Nothing here is game data: the script holds the menus' pointer positions and
the modules' names (files/rel/<name>.rel.lz on the player's disc).
"""

from __future__ import annotations

import argparse
import concurrent.futures
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from replay_check import prepared_save  # noqa: E402
TYPES = {"4p": (-0.28, 0.28), "13": (0.28, 0.28), "11": (-0.28, -0.26), "pair": (0.28, -0.26)}
COLUMNS = (-0.5625, -0.1875, 0.1875, 0.5625)
ROWS = (0.417, 0.056, -0.306)
NEXT_PAGE = (0.83, 0.056)  # the list's right arrow
MII = (0, 0.056)  # where most minigames show "Point at your Mii, then press A"


def split_events(text: str) -> list[tuple[float, str]]:
    out = []
    for e in filter(None, text.split(",")):
        at = float(e.split("@")[1].split("+")[0])
        out.append((at, e))
    return out


def script(tile: dict, derby: dict) -> tuple[str, str]:
    """The pointer and button script for a tile, from the Derby Dash scene's (which picks 4 Player's first tile)."""
    pointer = [p for p in derby["pointer"].split(";") if "@" not in p or float(p.split("@")[1]) < 220]
    buttons = [e for at, e in split_events(derby["input"]) if at < 225]
    page = tile.get("page", 0)
    x, y = COLUMNS[tile["col"]], ROWS[tile["row"]]
    tx, ty = TYPES[tile["type"]]
    pointer += [f"{tx},{ty}@220", f"{NEXT_PAGE[0]},{NEXT_PAGE[1]}@228", f"{x},{y}@{228 + 3 * page + 2}",
                "0.53,-0.72@262", "0,0@275"]
    buttons += [f"A@{229 + 3 * k}" for k in range(page)]
    buttons += [f"A@{228 + 3 * page + 4}", f"A@{236 + 3 * page + 4}"]
    buttons += [e for at, e in split_events(derby["input"]) if at >= 246]
    mii = tile.get("mii", MII)
    if mii:  # point at your Mii and press A (where a minigame asks; harmless elsewhere, it's after the start)
        pointer.append(f"{mii[0]},{mii[1]}@290")
        buttons += ["A@292", "A@294"]
    buttons += tile.get("extra", [])
    return ";".join(pointer), ",".join(buttons)


def play(args, tile: dict, derby: dict) -> str:
    name = f"{tile['type']}-p{tile.get('page', 0)}-r{tile['row']}c{tile['col']}"
    pointer, buttons = script(tile, derby)
    with tempfile.TemporaryDirectory(prefix="sweep-") as tmp:
        save = Path(tmp) / "save"
        shutil.copytree(args.save, save, ignore=shutil.ignore_patterns("*.log", "*.lock"))
        env = dict(os.environ)
        env.update({"PARTY_SAVE_DIR": str(save), "PARTY_REPLAY": "1", "PARTY_REPLAY_RETRACES": str(tile.get("retraces", 30000)),
                    "PARTY_INPUT": buttons, "PARTY_POINTER": pointer})
        log = Path(args.out) / f"{name}.log"
        with open(log, "wb") as lf:
            code = subprocess.run([args.game, "--offscreen", args.disc], env=env, stdout=lf, stderr=subprocess.STDOUT).returncode
    text = log.read_text(encoding="utf-8", errors="replace")
    linked = re.findall(r"modules: (m[gs]\d+) \((\d+)\) linked", text)
    if not linked:
        if tile.get("optional"):  # a place in a list that may be empty
            return f"ok   {name}: no minigame there"
        return f"FAIL {name}: no minigame linked (exit {code})"
    module, ident = linked[0]
    ended = re.search(rf"unlinked \(module {ident}\)\n[^\n]*inst \(106\) linked", text) is not None
    plays = tile.get("expect") == "plays"  # runs, but needs a player to end
    ok = code == 0 and (ended or plays) and module == tile.get("module", module) and "fatal" not in text.lower()
    what = "ran to its end" if ended else "runs (it needs a player to end)" if plays else "did not end"
    expected = "" if module == tile.get("module", module) else f" (expected {tile['module']})"
    return f"{'ok  ' if ok else 'FAIL'} {name}: {module}{expected} {what}"


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--game", required=True)
    p.add_argument("--disc", required=True)
    p.add_argument("--save", help="a user folder with the game's save (default: one made by the game's first start)")
    p.add_argument("--out", required=True)
    p.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) // 3))
    p.add_argument("--only", help="modules to play (mg400,mg405,...)")
    args = p.parse_args()
    Path(args.out).mkdir(parents=True, exist_ok=True)
    if args.save is not None and not Path(args.save).is_dir():
        sys.exit(f"--save {args.save}: no such folder")
    scratch = tempfile.TemporaryDirectory(prefix="sweep-save-")
    args.save = str(prepared_save(args.game, args.disc, args.save, Path(scratch.name), Path(args.out)))
    derby = json.loads((HERE / "replay_scenes.json").read_text(encoding="utf-8"))["derby_dash"]
    tiles = [t for t in json.loads((HERE / "minigame_sweep.json").read_text(encoding="utf-8"))["tiles"]]
    if args.only:
        wanted = set(args.only.split(","))
        tiles = [t for t in tiles if t.get("module") in wanted]
    failed = 0
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        for line in pool.map(lambda t: play(args, t, derby), tiles):
            print(line, flush=True)
            failed += line.startswith("FAIL")
    print(f"{len(tiles) - failed} of {len(tiles)} minigames passed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
