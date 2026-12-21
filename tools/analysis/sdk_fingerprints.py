#!/usr/bin/env python3
"""Write recomp/src/sdk_fingerprints.inc: what qilin's SDK matcher (recomp/src/
sdk_match.cpp) finds each SDK function the runtime uses by, in any build of
Wii Party, at lift time.

party/src/sdk_symbols.inc (tools/analysis/sdk_symbols.py) says where each SDK
function and variable sits in the supported build (SUPE01 revision 0). This
script turns that table into shapes: for every function, the length and a
64-bit hash of its code with the relocated fields masked out (as
sdk_symbols.py masks them: branch targets, the low halves of addresses,
small-data offsets), and, for a function whose shape isn't unique in the build
(a one-instruction stub, a function linked twice, WPAD's forwarders to WUD),
its distance from the nearest unique functions before and after it. No code is
copied: only lengths, hashes and distances. A function's length is where the
lifter's own function discovery ends it (`qilin cfg --json`, with Wii Party's
shared epilogues), less the padding after it.

`qilin lift` (and `qilin sdk`) then finds each function in the main.dol it is
given by those shapes: a shape found exactly once is the function; one next to
a found function is checked where the distance says. A build whose main.dol is
the supported one (by SHA-256) must come out exactly as the table says
(pinned); any other build of the game is taken unchecked, and lifting stops
naming each function it can't find.

Also written: the table itself as pins (the supported build's addresses, for
that check) and the variables' recipes (sdk_symbols.py's VARIABLES). No build
of Wii Party is described from a decompilation's map (DESCRIBED is empty: there
is no decompilation of it).

  python tools/analysis/sdk_fingerprints.py --qilin <qilin> --dol SUPE01=<disc>/sys/main.dol
      [-o recomp/src/sdk_fingerprints.inc]

The main.dol must be the supported build (the SHA-256 in tools/analysis/games.py).
"""
import argparse
import bisect
import hashlib
import json
import pathlib
import re
import struct
import subprocess
import tempfile

import numpy  # (the hashes of every window of the text, at once)

import games as games_py
import sdk_symbols

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent

# The supported builds, in the table's column order (party/src/sdk_symbols.inc has one column).
BUILDS = [games_py.GAMES["party"]]
# Builds described from a decompilation's symbol map, with no disc here to check them on: none for Wii Party.
DESCRIBED = []
HASH_BASE = 0x100000001B3  # the polynomial hash's base (sdk_match.cpp's kBase)
MASK64 = (1 << 64) - 1
MIN_SEARCH_WORDS = 4  # shorter shapes are found only next to a found function (sdk_match.cpp's kMinSearchWords)


def read_table():
    text = (ROOT / "party/src/sdk_symbols.inc").read_text()
    rows = []
    for m in re.finditer(r'\{"(\w+)", (0x[0-9A-F]{8})u\},', text):
        rows.append((m.group(1), [int(m.group(2), 16)]))
    if not rows:
        raise SystemExit("party/src/sdk_symbols.inc: no rows")
    return rows


def poly(words):
    h = 0
    for w in words:
        h = (h * HASH_BASE + w) & MASK64
    return h


class Text:
    """A main.dol's text sections as masked words, with prefix hashes for any window."""

    def __init__(self, dol):
        self.sections = []
        for a, size, off in dol.text():
            n = size // 4
            prefix = [0] * (n + 1)
            for i, w in enumerate(struct.unpack(">%dI" % n, dol.raw[off:off + n * 4])):
                prefix[i + 1] = (prefix[i] * HASH_BASE + sdk_symbols.mask_word(w)) & MASK64
            self.sections.append((a, n, prefix, numpy.array(prefix, dtype=numpy.uint64)))

    def at(self, addr, n):
        for a, count, prefix, _ in self.sections:
            if a <= addr and addr + 4 * n <= a + 4 * count:
                i = (addr - a) // 4
                return (prefix[i + n] - prefix[i] * pow(HASH_BASE, n, 1 << 64)) & MASK64
        return None

    def count(self, n, h):
        """How many windows of n words hash to h (numpy's uint64 wraps as the hash does)."""
        hits = 0
        p = numpy.uint64(pow(HASH_BASE, n, 1 << 64))
        for a, count, _, prefix in self.sections:
            if n <= count:
                with numpy.errstate(over="ignore"):
                    hits += int(numpy.count_nonzero(prefix[n:] - prefix[:count - n + 1] * p == numpy.uint64(h)))
        return hits


def function_extents(qilin, dol_path):
    with tempfile.TemporaryDirectory() as tmp:
        out = pathlib.Path(tmp) / "cfg.json"
        subprocess.run([qilin, "cfg", dol_path, "--json", str(out)], check=True, stdout=subprocess.DEVNULL)
        cfg = json.loads(out.read_text())
    return {int(f["start"], 16): int(f["end"], 16) for f in cfg["functions"]}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--qilin", required=True, help="the qilin program (for qilin cfg)")
    ap.add_argument("--dol", action="append", default=[], help="ID=main.dol, one for each supported build")
    ap.add_argument("-o", default=str(ROOT / "recomp/src/sdk_fingerprints.inc"))
    args = ap.parse_args()
    paths = dict(d.split("=", 1) for d in args.dol)
    rows = read_table()
    variables = {v[0] for v in sdk_symbols.VARIABLES}

    out = ["// Generated by tools/analysis/sdk_fingerprints.py from party/src/sdk_symbols.inc and the supported",
           "// build's main.dol: do not edit. What qilin's SDK matcher (sdk_match.cpp) finds each SDK function",
           "// by: lengths, hashes of masked code and distances, no code. Included with these macros defined:",
           "//   SDK_BUILD(index, id, revision, sha256, sha1, checked, source)",
           "//   SDK_ROW(name, is_variable)                         the table's rows, in order",
           "//   SDK_PIN(build, name, address)                      where a build has it (0: not in it)",
           "//   SDK_SHAPE(build, name, words, hash, before, before_distance, after, after_distance)",
           "//   SDK_VARIABLE(name, function, recipe)               sdk_symbols.py's VARIABLES"]
    for i, g in enumerate(BUILDS):
        out.append('SDK_BUILD(%d, "%s", %d, "%s", "", true, "party/src/sdk_symbols.inc")'
                   % (i, g["id"], g["revision"], g["sha256"]))
    for name, cols in rows:
        out.append('SDK_ROW("%s", %s)' % (name, "true" if name in variables else "false"))
    for i, g in enumerate(BUILDS):
        for name, cols in rows:
            if cols[i]:
                out.append('SDK_PIN(%d, "%s", 0x%08Xu)' % (i, name, cols[i]))
    for i, g in enumerate(BUILDS):
        dol_path = paths.get(g["id"])
        if not dol_path:
            raise SystemExit(f"--dol {g['id']}=<main.dol> is needed")
        dol = sdk_symbols.Dol(dol_path)
        sha = hashlib.sha256(dol.raw).hexdigest()
        if sha != g["sha256"]:
            raise SystemExit(f"{dol_path} isn't {g['title']}'s supported build (SHA-256 {sha})")
        extents = function_extents(args.qilin, dol_path)
        starts = sorted(extents)
        text = Text(dol)
        shapes = []
        for name, cols in rows:
            a = cols[i]
            if name in variables or not a:
                continue
            end = extents.get(a)
            if end is None:  # (an entry into a function: to the next start)
                end = starts[bisect.bisect_right(starts, a)]
            while end > a + 4 and dol.u32(end - 4) == 0:  # the padding to the next function
                end -= 4
            n = (end - a) // 4
            h = text.at(a, n)
            unique = n >= MIN_SEARCH_WORDS and text.count(n, h) == 1
            shapes.append(dict(name=name, a=a, n=n, h=h, unique=unique))
        anchors = sorted((s["a"], s["name"]) for s in shapes if s["unique"])
        keys = [a for a, _ in anchors]
        for s in shapes:
            before = after = ("", 0)
            if not s["unique"]:
                k = bisect.bisect_left(keys, s["a"])
                if k > 0:
                    before = (anchors[k - 1][1], s["a"] - anchors[k - 1][0])
                k = bisect.bisect_right(keys, s["a"])
                if k < len(anchors):
                    after = (anchors[k][1], anchors[k][0] - s["a"])
                if not before[0] and not after[0]:
                    raise SystemExit(f"{g['id']}: {s['name']} has no unique function near it")
            out.append('SDK_SHAPE(%d, "%s", %d, 0x%016XULL, "%s", 0x%X, "%s", 0x%X)'
                       % (i, s["name"], s["n"], s["h"], before[0], before[1], after[0], after[1]))
        print(f"{g['id']}: {len(shapes)} functions, {sum(s['unique'] for s in shapes)} by their own shape, "
              f"the rest next to one")
    for name, fn, how in sdk_symbols.VARIABLES:
        out.append('SDK_VARIABLE("%s", "%s", "%s")' % (name, fn, how))
    pathlib.Path(args.o).write_text("\n".join(out) + "\n", newline="\n")
    print(f"wrote {args.o}")


if __name__ == "__main__":
    main()
