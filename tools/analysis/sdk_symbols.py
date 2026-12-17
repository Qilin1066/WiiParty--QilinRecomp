#!/usr/bin/env python3
"""Write party/src/sdk_symbols.inc: where each SDK function and variable the
runtime replaces or reads sits in Wii Party's main.dol (SUPE01).

The reference is Wii Sports Resort (RZTE01 rev 1), whose SDK (2009) is the
nearest the family has mapped: tools/analysis/resort_sdk_symbols.tsv holds its
addresses (from the family's Wii project: Wii Sports' from the ogws symbol
map, CC0, Resort's by matching and by reading its code). Every function of
Resort's (its list from `qilin cfg --json`) is matched against Wii Party's code
with the relocated fields masked out (branch targets, the low halves of
addresses, small-data offsets): a pattern found exactly once is that function,
and a function next to a matched one is checked where the distance from it
says. A second pass aligns the functions between two found ones, Resort's in
order against Wii Party's in order, each pair scored by how alike their masked
code is (equal, or at least 60% the same instructions in order, at sizes
within a third of each other). What matching can't find (functions Resort
doesn't have, or that Wii Party's December 2009 SDK changed) is in PARTY_READ,
found by reading Wii Party's code; each must start a function, and must agree
with what exact matching finds. What isn't found is 0 in the table.

Variables come from the code that uses them (see VARIABLES below).

  python tools/analysis/sdk_symbols.py --resort <Resort disc>/sys/main.dol --resort-cfg <qilin cfg --json of it>
      --party <Wii Party disc>/sys/main.dol --party-cfg <qilin cfg --json of it> [-o party/src/sdk_symbols.inc]
"""
import argparse
import bisect
import difflib
import json
import pathlib
import re
import struct

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent

# The functions the runtime replaces or calls (party/src/*.cpp), by their SDK names.
FUNCTIONS = """
DBInit OSInit OSRegisterVersion OSGetConsoleType InitializeUART WriteUARTN __TRK_write_console OSPanic
OSSetErrorHandler PPCSync PPCHalt PPCMfhid2 PPCMthid2 PPCMfwpar PPCMtwpar OSDisableInterrupts OSEnableInterrupts
OSRestoreInterrupts DCEnable DCInvalidateRange DCFlushRange DCStoreRange DCFlushRangeNoSync DCStoreRangeNoSync
DCZeroRange ICInvalidateRange ICFlashInvalidate ICEnable OSGetPhysicalMem2Size OSGetConsoleSimulatedMem1Size
OSGetConsoleSimulatedMem2Size OSSetResetCallback OSSetPowerCallback LCEnable LCDisable LCLoadBlocks LCStoreBlocks
LCStoreData LCQueueLength LCQueueWait __OSSetInterruptHandler __OSGetInterruptHandler __OSMaskInterrupts
__OSUnmaskInterrupts OSSetCurrentContext OSClearContext OSRegisterShutdownFunction OSGetTime OSGetTick
OSTicksToCalendarTime NETGetUniversalCalendar OSCalendarTimeToTicks OSReturnToMenu OSReturnToDataManager OSShutdownSystem OSRestart
OSGetResetCode OSGetFontEncode OSInitFont OSGetFontTexture OSGetFontWidth
OSGetMEM1ArenaLo OSGetMEM1ArenaHi OSGetMEM2ArenaLo OSGetMEM2ArenaHi __OSThreadInit
OSGetCurrentThread OSCreateThread OSResumeThread OSSuspendThread OSYieldThread OSExitThread OSCancelThread
OSJoinThread OSDetachThread OSIsThreadTerminated OSSetThreadPriority OSGetThreadPriority OSSetSwitchThreadCallback
OSSleepThread OSWakeupThread OSInitThreadQueue OSSleepTicks OSInitMutex OSLockMutex OSUnlockMutex OSTryLockMutex
OSInitCond OSWaitCond OSSignalCond OSInitMessageQueue OSSendMessage OSReceiveMessage OSJamMessage OSCreateAlarm
OSSetAlarm OSSetPeriodicAlarm OSCancelAlarm OSSetAlarmUserData OSGetAlarmUserData
DVDInit DVDConvertPathToEntrynum DVDFastOpen DVDOpen DVDClose DVDReadPrio DVDReadAsyncPrio DVDCancel
DVDCancelAsync DVDGetCommandBlockStatus DVDGetDriveStatus DVDSetAutoInvalidation DVDChangeDir DVDGetCurrentDir
NANDInit NANDCreate NANDPrivateCreate NANDPrivateCreateAsync NANDCreateAsync NANDDelete NANDPrivateDelete
NANDDeleteAsync NANDPrivateDeleteAsync NANDRead NANDReadAsync NANDWrite NANDWriteAsync NANDSeek NANDSeekAsync
NANDCreateDir NANDPrivateCreateDir NANDCreateDirAsync NANDPrivateCreateDirAsync NANDMove NANDGetLength
NANDGetLengthAsync NANDSetUserData NANDGetUserData NANDOpen NANDPrivateOpen NANDOpenAsync NANDPrivateOpenAsync
NANDClose NANDCloseAsync NANDSafeOpen NANDSafeClose NANDPrivateSafeOpenAsync NANDSafeCloseAsync NANDChangeDir
NANDChangeDirAsync NANDGetCurrentDir NANDGetHomeDir NANDGetType NANDPrivateGetTypeAsync NANDCheck NANDCheckAsync
NANDInitBanner NANDGetStatus NANDPrivateGetStatusAsync
SCInit SCCheckStatus SCGetAspectRatio SCGetEuRgb60Mode SCGetLanguage SCGetProgressiveMode SCGetSoundMode
SCGetProductArea SCGetDisplayOffsetH SCGetIdleMode SCGetScreenSaverMode SCGetCounterBias SCGetBtDpdSensibility
SCGetWpadMotorMode SCSetWpadMotorMode SCGetWpadSensorBarPosition SCGetWpadSpeakerVolume SCSetWpadSpeakerVolume
SCGetBtDeviceInfoArray SCSetBtDeviceInfoArray SCFlushAsync
VIInit VISetPreRetraceCallback VISetPostRetraceCallback VIWaitForRetrace VIConfigure VIFlush VISetNextFrameBuffer
VIGetCurrentFrameBuffer VISetBlack VIGetRetraceCount VIGetTvFormat VIGetScanMode VIGetDTVStatus VISetTrapFilter
VIResetDimmingCount VIEnableDimming
NWC24OpenLib NWC24CloseLib NWC24GetMyUserId NWC24InitMsgObj NWC24SetMsgToId NWC24SetMsgText NWC24SetMsgFaceData
NWC24SetMsgAltName NWC24SetMsgMBNoReply NWC24SetMsgMBRegDate NWC24CommitMsg NWC24SuspendScheduler
NWC24ResumeScheduler NWC24IsMsgLibOpened
SIGetType ESP_ReadContentFile ESP_SeekContentFile PADControlMotor DVDCheckDiskAsync OSExecl
WPADInit WPADStartSimpleSync WPADStopSimpleSync WPADStartFastSimpleSync WPADSetSimpleSyncCallback
WPADRegisterAllocator WPADGetStatus WPADGetRadioSensitivity WPADGetSensorBarPosition WPADGetAccGravityUnit
WPADDisconnect WPADProbe WPADSetSamplingCallback WPADSetConnectCallback WPADSetExtensionCallback WPADGetDataFormat
WPADSetDataFormat WPADGetInfoAsync WPADControlMotor WPADEnableMotor WPADIsMotorEnabled WPADSaveConfig WPADRead
WPADIsSpeakerEnabled WPADControlSpeaker WPADGetSpeakerVolume WPADSetSpeakerVolume WPADCanSendStreamData
WPADSendStreamData WPADGetDpdSensitivity WPADIsDpdEnabled WPADGetDpdFormat WPADControlDpd WPADControlBLC
WPADWriteExtReg WPADReadExtReg WPADIsUsedCallbackByKPAD WPADGetAddress WPADGetWorkMemorySize
WPADSetClearDeviceCallback WPADStartClearDevice WPADSetSensorBarPower WPADReadFaceData
WPADSetAutoSleepTime WPADiGetMplsStatus WPADiControlMpls WPADiGetMplsCalibration WPADSetCallbackByKPAD
SCGetMplsMoviePlay
""".split()

# Functions the runtime needs that the family's Wii games don't link, or that matching
# doesn't find in Wii Party: by reading its code (what each does, whom it calls and who
# calls it). A name with an underscore after the library's is no SDK name, but says what
# the function is.
PARTY_READ = {
    # WPAD's forwarders to WUD (8017B610-8017B660, each a lone `b`), by their targets' names in the
    # Rhythm Heaven Fever decomp's WUD (WUDStartSyncSimple ... WUDGetStatus): Resort's eight
    # forwarders are six here, and matching by target can't tell its two callback setters apart.
    "WPADStartSimpleSync": 0x8017B610,
    "WPADSetSimpleSyncCallback": 0x8017B640,
    # NANDMove (it calls nandMove, just before it); NANDGetStatus's code matches it too.
    "NANDMove": 0x8016B930,
    # What Resort doesn't have, or has too differently, found by reading Wii Party's code:
    "OSJamMessage": 0x8013D460,            # OSSendMessage's twin, at the queue's head
    "OSRestart": 0x8013E460,               # __OSHotReset, then OSPanic
    "DVDSetAutoInvalidation": 0x8015A420,  # swaps an r13 flag
    # NAND's creators, by their calls to nandCreate (8016AD30) and nandCreateDir (8016B530) with
    # (..., async, private): Wii Party's NAND is laid out unlike Resort's.
    "NANDCreate": 0x8016AE70,                 # nandCreate(path, perm, attr, 0, 0, 0)
    "NANDPrivateCreate": 0x8016AEF0,          # (..., 0, 0, 1)
    "NANDPrivateCreateAsync": 0x8016AF70,     # (..., cb, block, 1, 1): RFL's database
    "NANDCreateDir": 0x8016B680,              # nandCreateDir(path, perm, attr, 0, 0, 0)
    "NANDPrivateCreateDirAsync": 0x8016B700,  # (..., cb, block, 1, 1)
    "WPADIsUsedCallbackByKPAD": 0x801824B0,  # reads WPADSetCallbackByKPAD's flag (801824C0)
    # What the runtime replaces that the table didn't have (party/src/sdk_party.cpp, coroutines.cpp,
    # modules.cpp named them by their addresses before): here so that `qilin lift` finds them in any
    # build by their shape (tools/analysis/sdk_fingerprints.py).
    "DCTouchRange": 0x80137A60,                 # dcbt over the range
    "OSGetStackPointer": 0x801383F0,            # mr r3,r1
    "OSSwitchFiber": 0x80138400,                # calls pc on another stack
    "OSSwitchFiberEx": 0x80138430,              # the same with four arguments
    "OS_TakeStateEventCallback": 0x801413E0,    # after OSSetPowerCallback: clears a state-event callback, returns the one before
    "VIGetNextField": 0x80148A40,
    "VISetTimeToDimming": 0x80148F10,           # after VIEnableDimming
    "DVDSetAutoFatalMessaging": 0x8015BAB0,
    "DVD_SetAutoFatalMessaging2": 0x8016EA10,   # its twin: the same code, its own flag
    "WPAD_RestartIdleTime": 0x8017C980,         # OSGetTime into a channel's +0xAE8 (the auto-sleep count)
    "__setjmp": 0x801C8A1C,                     # (NDcube's coroutines: coroutines.cpp)
    "longjmp": 0x801C8B20,
    "OSLink": 0x8013CE00,                       # li r5,0; b Link (8013CB10)
    "OSUnlink": 0x8013D050,
}
EXTRA = [n for n in PARTY_READ if n not in FUNCTIONS]

# Variables: (name, function, how). "pair:N": the Nth address built by a lis/addi pair
# in the function, in the order the pairs complete. "pair-after:WORD:N": the same,
# counting from the instruction WORD. "sda": the first r13-relative access in it.
VARIABLES = [
    ("DefaultThread", "__OSThreadInit", "pair:0"),
    ("_stack_addr", "__OSThreadInit", "pair:1"),   # the main stack's top (its OSThread's stackBase)
    ("_stack_end", "__OSThreadInit", "pair:2"),    # its end
    ("__ArenaLo", "OSInit", "pair-after:8064310C:0"),  # MEM1's arena start with no debugger
    ("__OSArenaLo", "OSGetMEM1ArenaLo", "sda"),
    ("__OSArenaHi", "OSGetMEM1ArenaHi", "sda"),
    ("s_mem2ArenaLo", "OSGetMEM2ArenaLo", "sda"),
    ("s_mem2ArenaHi", "OSGetMEM2ArenaHi", "sda"),
]


class Dol:
    def __init__(self, path):
        self.raw = pathlib.Path(path).read_bytes()
        h = self.raw
        offs = struct.unpack(">18I", h[0:72])
        addrs = struct.unpack(">18I", h[72:144])
        sizes = struct.unpack(">18I", h[144:216])
        self.sections = [(addrs[i], sizes[i], offs[i], i < 7) for i in range(18) if sizes[i]]
        # r13 as __init_registers sets it: its first lis r13 / ori r13, in .init
        self.sda = 0
        a, s, o, t = self.sections[0]
        for i in range(o, o + s - 4, 4):
            w, lo = struct.unpack(">II", h[i:i + 8])
            if w >> 16 == 0x3DA0 and lo >> 16 == 0x61AD:
                self.sda = ((w & 0xFFFF) << 16) | (lo & 0xFFFF)
                break

    def read(self, addr, n):
        for a, s, o, t in self.sections:
            if a <= addr and addr + n <= a + s:
                return self.raw[o + addr - a:o + addr - a + n]
        return None

    def u32(self, addr):
        b = self.read(addr, 4)
        return struct.unpack(">I", b)[0] if b else None

    def text(self):
        return [(a, s, o) for a, s, o, t in self.sections if t]


def mask_word(w):
    op = w >> 26
    ra = (w >> 16) & 31
    if op == 18:
        return w & 0xFC000003
    if op in (12, 13, 14, 15, 24, 25):
        return w if op == 14 and ra == 0 else w & 0xFFFF0000
    if 32 <= op <= 55:
        return w if ra == 1 else w & 0xFFFF0000
    if op in (56, 57, 60, 61):
        return w if ra == 1 else w & 0xFFFFF000
    return w


def masked(blob):
    n = len(blob) // 4
    return struct.pack(">%dI" % n, *[mask_word(w) for w in struct.unpack(">%dI" % n, blob[:n * 4])])


def match(funcs, ref, dol):
    """name -> address in `dol`, for the functions found."""
    texts = [(a, masked(dol.raw[o:o + s])) for a, s, o in dol.text()]

    def find_all(pat):
        hits = []
        for a, blob in texts:
            i = blob.find(pat)
            while i >= 0:
                if i % 4 == 0:
                    hits.append(a + i)
                i = blob.find(pat, i + 4)
        return hits

    def at(addr, n):
        b = dol.read(addr, n)
        return masked(b) if b and len(b) == n else None

    pats, found = {}, {}
    for a, size, name, o in funcs:
        b = ref.read(a, size)
        if not b or size < 4:
            continue
        pats[a] = masked(b)
        if size >= 16:
            hits = find_all(pats[a])
            if len(hits) == 1:
                found[a] = hits[0]
    changed = True
    while changed:
        changed = False
        for i, (a, size, name, o) in enumerate(funcs):
            if a in found or a not in pats:
                continue
            for j in (i - 1, i + 1):
                if 0 <= j < len(funcs) and funcs[j][0] in found and funcs[j][3] == o:
                    guess = found[funcs[j][0]] + (a - funcs[j][0])
                    if at(guess, size) == pats[a]:
                        found[a] = guess
                        changed = True
                        break
    names = {}
    for a, size, name, o in funcs:
        if a in found and name not in names:
            names[name] = found[a]
    return names


def align(funcs, ref, dol, cfg, found):
    """More of `found` (name -> address in `dol`): between each two functions found, Wii
    Sports' functions in order aligned against `dol`'s (cfg: qilin cfg --json), by
    how alike their masked code is. Rounds until nothing more is found."""
    rfuncs = sorted((int(f["start"], 16), int(f["end"], 16)) for f in cfg["functions"])
    rstarts = [a for a, e in rfuncs]
    sfuncs = [(a, size) for a, size, name, o in funcs]
    sstarts = [a for a, s in sfuncs]

    def words(d, a, n):
        b = d.read(a, n) or b""
        k = len(b) // 4
        w = [mask_word(x) for x in struct.unpack(">%dI" % k, b[:k * 4])]
        while w and w[-1] == 0:  # the padding to the next function
            w.pop()
        return tuple(w)

    def alike(x, y):
        if not x or not y:
            return 0.0
        if x == y:
            return 1.0
        if not 0.75 <= len(y) / len(x) <= 4 / 3:
            return 0.0
        return difflib.SequenceMatcher(None, x, y, autojunk=False).ratio()

    by_addr = {a: found[name] for a, size, name, o in funcs if name in found}
    while True:
        anchors = sorted(by_addr.items())
        new = {}
        for (a0, r0), (a1, r1) in zip(anchors, anchors[1:]):
            if not r0 < r1 or r1 - r0 > 0x8000 or a1 - a0 > 0x8000:
                continue
            s = [f for f in sfuncs[bisect.bisect_right(sstarts, a0):bisect.bisect_left(sstarts, a1)] if f[0] not in by_addr]
            r = [(a, e - a) for a, e in rfuncs[bisect.bisect_right(rstarts, r0):bisect.bisect_left(rstarts, r1)]]
            if not s or not r or len(s) * len(r) > 4000:
                continue
            sw = [words(ref, a, n) for a, n in s]
            rw = [words(dol, a, n) for a, n in r]
            best = [[0.0] * (len(r) + 1) for _ in range(len(s) + 1)]
            move = [[0] * (len(r) + 1) for _ in range(len(s) + 1)]
            for i in range(1, len(s) + 1):
                for j in range(1, len(r) + 1):
                    options = [(best[i - 1][j], 1), (best[i][j - 1], 2)]
                    score = alike(sw[i - 1], rw[j - 1])
                    if score >= 0.6:
                        options.append((best[i - 1][j - 1] + score, 3))
                    best[i][j], move[i][j] = max(options)
            i, j = len(s), len(r)
            while i and j:
                if move[i][j] == 3:
                    new[s[i - 1][0]] = r[j - 1][0]
                    i, j = i - 1, j - 1
                elif move[i][j] == 1:
                    i -= 1
                else:
                    j -= 1
        if not new:
            break
        by_addr.update(new)
    for a, size, name, o in funcs:
        if a in by_addr and name not in found:
            found[name] = by_addr[a]
    return found


def branch_target(dol, a):
    """A thunk's target: the function at `a` is a lone `b` (with padding after it), else None."""
    w = dol.u32(a)
    if w is None or w >> 26 != 18 or w & 3:
        return None
    off = w & 0x03FFFFFC
    return (a + (off - 0x04000000 if off & 0x02000000 else off)) & 0xFFFFFFFF


def variable(dol, start, how):
    """Evaluate a recipe on the function at `start`."""
    hi = {}
    pairs = []
    counting = not how.startswith("pair-after:")
    if how.startswith("pair-after:"):
        _, word, n = how.split(":")
        word, n = int(word, 16), int(n)
    elif how.startswith("pair:"):
        n = int(how.split(":")[1])
    for a in range(start, start + 0x800, 4):
        w = dol.u32(a)
        if w is None or w == 0x4E800020:  # blr: the function's end
            break
        op, rd, ra, imm = w >> 26, (w >> 21) & 31, (w >> 16) & 31, w & 0xFFFF
        simm = imm - 0x10000 if imm & 0x8000 else imm
        if how == "sda" and 32 <= op <= 47 and ra == 13:
            return (dol.sda + simm) & 0xFFFFFFFF
        if not counting:
            counting = w == word
            continue
        if op == 15 and ra == 0:
            hi[rd] = imm << 16
        elif op == 14 and ra in hi and ra != 0:
            pairs.append((hi.pop(ra) + simm) & 0xFFFFFFFF)
            if len(pairs) > n:
                return pairs[n]
    return 0


def load_reference(path):
    names = []
    for line in pathlib.Path(path).read_text().splitlines():
        if line.startswith("#") or not line.strip():
            continue
        name, addr = line.split("\t")
        names.append((name, int(addr, 16)))
    return names


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--resort", required=True)
    ap.add_argument("--resort-cfg", required=True, help="qilin cfg --json of Resort's main.dol")
    ap.add_argument("--party", required=True)
    ap.add_argument("--party-cfg", required=True, help="qilin cfg --json of Wii Party's main.dol")
    ap.add_argument("--reference", default=str(ROOT / "tools/analysis/resort_sdk_symbols.tsv"))
    ap.add_argument("-o", default=str(ROOT / "party/src/sdk_symbols.inc"))
    args = ap.parse_args()

    reference = load_reference(args.reference)
    resort, party = Dol(args.resort), Dol(args.party)
    rcfg = json.loads(pathlib.Path(args.resort_cfg).read_text())
    pcfg = json.loads(pathlib.Path(args.party_cfg).read_text())
    named = {a: n for n, a in reference if a}
    # Every Resort function is a pattern (named ones by their SDK names), so that what is
    # found anchors the alignment around the ones the runtime needs.
    funcs = []
    for f in rcfg["functions"]:
        a, e = int(f["start"], 16), int(f["end"], 16)
        funcs.append((a, e - a, named.get(a, "f_%08X" % a), "all"))
    funcs.sort()
    exact = match(funcs, resort, party)
    found = align(funcs, resort, party, pcfg, dict(exact))
    starts = {int(f["start"], 16) for f in pcfg["functions"]}
    # Thunks (a lone `b`, as WPAD's forwarders to WUD): every one looks alike once the branch is
    # masked, so each is placed by its target instead: the Wii Party thunk that branches to what the
    # Resort one's target matched; none, and the name isn't in Wii Party.
    names_at = {a: n for a, size, n, o in funcs}
    party_thunks = {}
    for a in sorted(starts):
        t = branch_target(party, a)
        if t is not None:
            party_thunks.setdefault(t, []).append(a)
    for a, size, name, o in funcs:
        t = branch_target(resort, a) if size <= 0x10 else None
        if t is None or name not in found:
            continue
        target = found.get(names_at.get(t, ""))
        at = party_thunks.get(target, []) if target else []
        if len(at) == 1:
            found[name] = at[0]
        else:
            del found[name]
    # Two names at one address: one of them is wrong; neither is kept (but one read from the code).
    for name, a in PARTY_READ.items():
        for other in [n for n, b in found.items() if b == a and n != name and not n.startswith("f_")]:
            print(f"{other} at {a:08X} is {name}'s (PARTY_READ): dropped")
            del found[other]
    claims = {}
    for name, a in found.items():
        if not name.startswith("f_"):
            claims.setdefault(a, []).append(name)
    for a, both in claims.items():
        if len(both) > 1:
            print(f"ambiguous: {' '.join(both)} at {a:08X}: dropped")
            for name in both:
                del found[name]
    for name, a in PARTY_READ.items():
        if a not in starts:
            raise SystemExit(f"PARTY_READ: {name} at {a:08X} starts no function in Wii Party")
        if exact.get(name, a) != a and branch_target(party, a) is None:
            raise SystemExit(f"PARTY_READ: {name} at {a:08X}, but matching finds it at {exact[name]:08X}")
        found[name] = a
    names = [n for n, a in reference if n not in {v[0] for v in VARIABLES}] + EXTRA
    out = ["// Generated by tools/analysis/sdk_symbols.py: where each SDK function and variable the",
           "// runtime uses sits in Wii Party (SUPE01), by matching Wii Sports Resort's SDK code",
           "// (tools/analysis/resort_sdk_symbols.tsv) and by reading Wii Party's code for what that",
           "// doesn't find. 0: not in the game, or not found.",
           "// name, Wii Party (SUPE01)"]
    missing = []
    for name in names:
        a = found.get(name, 0)
        if not a:
            missing.append(name)
        out.append('{"%s", 0x%08Xu},' % (name, a))
    for var, fn, how in VARIABLES:
        start = found.get(fn, 0)
        out.append('{"%s", 0x%08Xu},' % (var, variable(party, start, how) if start else 0))
    pathlib.Path(args.o).write_text("\n".join(out) + "\n", newline="\n")
    print(f"{len(names) - len(missing)} of {len(names)} functions; not found: {' '.join(missing)}")


if __name__ == "__main__":
    main()
