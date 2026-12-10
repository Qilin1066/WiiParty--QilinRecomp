# Relocatable modules

Wii Party keeps most of its code out of `main.dol`. Its scenes and minigames are relocatable modules (RELs), `files/rel/*.rel.lz`, compressed with the LZ77 variant of type 0x11:

| | Files | Distinct modules | PowerPC code |
|---|---|---|---|
| `main.dol` | 1 | | 1.9 MB |
| `files/rel/*.rel.lz` | 115 | 106 (nine minigames share a module with another: `mg408` is `mg215`, ...) | 55.6 MB |

The modules are REL version 3: `boot` (ID 1), `loading` (2), `menu` (3), `inst` (106), `openmess`, `ranking`, and the minigames and their variants (`mg100`–`mg509`, `mr*`, `ms*`), each about 450 KB of code, 0.9–1.2 MB with its data. The `/rel/wp.str` string table names them. The game loads one with its own loader (`8002B3xx`): it reads the file into its heap, decompresses it, allocates its BSS, calls `OSLink` (`8013CE00`: `li r5,0; b Link`), and later `OSUnlink` (`8013D050`). Every module imports only from `main.dol` (module 0) and from itself.

## Lifting a module at a place of its own

A REL can be linked anywhere, and the game links each where its heap has room. The lifted code can't follow it there cheaply: every address the module's code forms (the `lis`/`addi` pairs its relocations patch) would need the distance added at run time. Instead, each module is lifted at one fixed address of its own and the runtime links it there.

- **The module space** (`recomp/src/rel.hpp`): virtual `0x82000000`–`0x8FFFFFFF`, between MEM1's end and MEM2, where the Wii maps nothing. Every module of the disc has its place, in the order of the module IDs: its file's bytes, then its BSS, each on a page of its own. The 106 modules take about 120 MB of it. The layout comes from the modules' headers alone (their sizes and section tables), so the recompiler and the runtime compute the same one from the disc.
- **Linking** (`link_module`): the relocations against `main.dol` (absolute), against the module itself and against any other module of the layout (at its place), as the SDK's `Relocate` applies them.
- **Far branches**: a module's calls into `main.dol` are farther than a branch instruction's 32 MB reach. The linker leaves their displacement 0 and keeps their targets (`LinkedModule::far_branches`); the decoder's `Insn::far_target` carries each into the CFG and the lifter, which call `main.dol`'s lifted function by name. The image's code is never run, so the placeholder there doesn't matter.
- **The CFG** (`Cfg::set_external`, `add_entry`, `set_shared_tails`): calls and tail calls into `main.dol` are known functions; the prolog, epilog and unresolved handler are entries; and a branch from one function into another's epilogue (the module's compiler shares epilogues between functions with the same frame) makes that epilogue a function of its own, which the first tail-calls and the second falls into.
- **`qilin lift-rel <main.dol> --rel <files/rel> --module <name> -o <dir> --plan <plan> --files <n>`** writes `module.hpp`, `<name>_lifted_NNN.cpp` and `<name>_table.cpp` (names unique across modules, so MSBuild compiles them side by side with `/MP`; the module's functions and the SHA-256 of its decompressed file) into the build tree. CMake lifts each module named in `QILIN_PARTY_MODULES` (default `all`) on its own and generates `modules.cpp`, the list of what is built in. `--module all` lifts every module in one run, side by side on all cores, each into `<dir>/<name>/`, a file that is a copy of another once (as CMake does), and writes `<dir>/modules.cpp` itself: what the player kit's launcher runs.

## At run time (`party/src/modules.cpp`)

- At start, the disc's modules are placed again from their headers, and the used part of the module space is backed with memory.
- The dispatcher's table holds `main.dol`'s functions and every built module's (at their places, after `main.dol`'s).
- **`OSLink(module, bss)`**, natively: the module the game loaded must be the one the program was built with (its SHA-256); it is linked at its place with the recompiler's own linker, copied there, its BSS zeroed; the header the game holds is filled in as `Link` (`8013CB10`) does, but with the addresses of the place (the section table's entries, the BSS, the prolog, epilog and unresolved handler); and it goes on the OS's list of modules (`0x800030C8`). The game then calls the prolog through the header, which reaches the lifted code. The copy in the game's heap is left as it is until the game frees it.
- **`OSUnlink`** takes it off the list. Nothing has to be undone: no other module refers to it.
- A module the game links that wasn't built in (`QILIN_PARTY_MODULES`) stops the game, naming it.

## Size

A minigame module lifts to about 9.5 MB of C++ (mg100: 1,702 functions, all lifted), about 20 times its code, like `main.dol`. All 106 take about 1 GB of generated C++, which is why the build can name the modules it wants while the game is being brought up.
