"""The game this project lifts (Wii Party), and the family's three Wii games
whose code is the reference for it, for the scripts in tools/analysis.

Each entry: the build (disc ID, revision, title, main.dol's SHA-256, as in
recomp/src/dol.cpp), where the decompilation's symbols and splits for exactly
that build are in third_party/ (None: no decomp), the plan file, and the name
of the game's own code in the library tables. Disc paths are the player's:
pass --dol to the scripts.
"""
import os

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

GAMES = {
    "sports": dict(id="RSPE01", revision=1, title="Wii Sports (USA)",
                   sha256="dd68fe55d6c3d558ecb5a648457ca050dda9c1f6e403c02626017c729a575354",
                   decomp=os.path.join(ROOT, "third_party", "ogws", "RSPE01_01"), game="Game: Wii Sports (RPSports)",
                   text_data=((0x80006420, 0x800064A4), (0x800064B0, 0x800064C8))),
    "play": dict(id="RHAE01", revision=1, title="Wii Play (USA)",
                 sha256="ef8a9e3069168ac2f6f664ab5258a320dd4b748ff46d0f6142435801c1d49447",
                 decomp=os.path.join(ROOT, "third_party", "rhae", "RHAE01_01"), game="Game: Wii Play (RPParty)",
                 text_data=((0x80006420, 0x800064A4), (0x800064B0, 0x800064C8))),
    "resort": dict(id="RZTE01", revision=1, title="Wii Sports Resort (USA)",
                   sha256="95d273a31ebe1ef50fd1a1b847f75082525db970195126305dc967c119d8890e",
                   decomp=None, game="Game: Wii Sports Resort",
                   text_data=((0x80004380, 0x800043B0), (0x80006624, 0x800066A8), (0x800066B4, 0x800066CC))),
    "party": dict(id="SUPE01", revision=0, title="Wii Party (USA)",
                  sha256="f8f46694f942ded88fa6952ca5f93701100d304d63407978d4c700c1bdceab6c",
                  decomp=None, game="Game: Wii Party",
                  text_data=((0x80006678, 0x800066FC), (0x800066FC, 0x80006720)),
                  # NDcube's engine: what the evidence calls RP and EGG is the game's own code.
                  not_linked=("RP", "EGG"),
                  # .init: __check_pad3 to __init_hardware's cache flush, before the EABI runtime.
                  init_startup=(0x80004000, 0x800043C4),
                  # Two functions with OSAllocFromMEM1ArenaLo's code: the second takes MEM2's bound.
                  names={0x80137420: "OSAllocFromMEM2ArenaLo", 0x80138880: "OSReport", 0x80197AE0: "QueueLength",
                         0x80197BE0: "InitializeUART", 0x801739A0: "NWC24_801739A0", 0x80174090: "NWC24_80174090",
                         0x801790C0: "WBCSetupCalibration", 0x80179110: "WBCGetTGCWeight",
                         0x801C8A1C: "__setjmp", 0x801C8B20: "longjmp",
                         0x80170E30: "NWC24iRegister", 0x80170E70: "ENC_80170E70", 0x80173880: "ENC_80173880"}),
}
for key, g in GAMES.items():
    g["key"] = key
    g["plan"] = os.path.join(ROOT, "data", g["id"], "plan.tsv")


def game(key):
    if key not in GAMES:
        raise SystemExit(f"unknown game {key!r}: one of {', '.join(GAMES)}")
    return GAMES[key]
