# The download's details for the packaging scripts (sourced): one download
# per system, for Wii Party. Everything game-specific in it comes
# from here: the README templates' @NAME@ places (fill) and kit/game.txt with
# kit/games/<game>.txt (write_game_txt), which is all the launcher knows
# about the game (tools/player-kit/launcher/ADOPTING.md). The game is built
# once the player chooses its disc, with its `qilin identify --build` title
# and the plan of its build (data/<ID>[_<revision>]/plan.tsv, installed as
# kit/plans/<ID>[_<revision>].tsv). Each release, v<X.Y.Z>, has one download per system.
REPO="Qilin1066/WiiParty--QilinRecomp"
DOWNLOAD="wiiparty"                     # game.txt's game: the download's name
TITLE="Wii Party"                       # Play <TITLE>, the window, the macOS app
PACKAGE="WiiParty--QilinRecomp"
GAMES="wiiparty"
BOOT="main.dol"

# The game's details: game_details wiiparty sets GAME_TITLE, BUILD_TITLE,
# PRODUCT, DISC_VERSION and LIFT_FILES.
# BUILD_TITLE and PRODUCT name the supported (USA) build, which `qilin
# identify --build` is asked for: it also accepts the same game's disc of
# another region or revision (the disc ID's first three letters) once this
# download has that build's plan, unchecked ("checked": false), and refuses it
# with its SHA-256 until then.
game_details() {
    case "$1" in
    wiiparty) GAME_TITLE="Wii Party"; BUILD_TITLE="Wii Party (USA)"; PRODUCT="SUPE01"; LIFT_FILES=64 ;;
    *) echo "unknown game '$1' (wiiparty)" >&2; return 2 ;;
    esac
    DISC_VERSION="0"
}

# Fills a template's @NAME@ places with the download's details (@EXE_SUFFIX@
# is $EXE_SUFFIX: "" or ".exe").
fill() {
    sed -e "s|@DOWNLOAD@|$DOWNLOAD|g" -e "s|@TITLE@|$TITLE|g" -e "s|@PACKAGE@|$PACKAGE|g" -e "s|@BOOT@|$BOOT|g" \
        -e "s|@EXE_SUFFIX@|${EXE_SUFFIX:-}|g" "$1"
}

# Writes kit/game.txt (what the games share, and the download's names) and
# kit/games/<game>.txt (each game's own), one name=value a line:
#   write_game_txt <kit folder> <exe suffix: "" or .exe> <compiler> [<compiler_args>]
# with Windows line ends where GAME_TXT_CRLF=1. Every key is written, the
# launcher's defaults too, so the files say the whole story: the download's
# names and where releases are published (tags vX.Y.Z, one download per
# system), the data each game builds from (an extracted disc's folder;
# `build` is the known build's title in recomp/src/dol.cpp, which `qilin
# identify --build` checks), how it is recompiled (two steps: qilin lift of
# sys/main.dol with its build's own plan (--plans: kit/plans/<ID>.tsv for
# the supported disc, <ID>_<revision>.tsv for another region's or revision's), into LIFT_FILES files, and qilin lift-rel
# of every module in files/rel into gen/rel, with modules.cpp listing them, as
# CMakeLists.txt's target for the game), what a compile needs, how the game starts (<game>
# <folder>), and its iPad app's names (ios_settings: the iOS kit's Xcode
# project is one for the three).
#
# compile_memory_mb: what one compiler needs at its peak, with headroom (the
# launcher runs free memory / this many at once). Measured with llvm-mingw's
# Clang 23, the kit's cxxflags and -march=native on all 1,008 lifted files
# (about 1.1 MB of C++ each): a median of 140 MB (peak working set), 200 MB
# for 95 in 100, 420 MB for the largest (5.7 MB); the 16 largest, which the
# launcher compiles first and together, 270 MB each. build_space_mb: the lifted C++ (1.15 GB,
# the modules nearly all of it), its objects (0.6 GB with llvm-mingw's Clang)
# and the game with the one before it; cache_mb: the compiled files kept for
# the next build, three builds' worth.
write_game_txt() {
    kit_folder=$1
    suffix=$2
    mkdir -p "$kit_folder/games"
    {
        printf 'game=%s\ntitle=%s\n' "$DOWNLOAD" "$TITLE"
        printf 'games=%s\n' "$(printf '%s\n' $GAMES | paste -sd ';' - | sed 's/;/; /g')"
        printf 'boot=%s\n' "$BOOT"
        printf 'package=%s\nrepo=%s\nrelease_tag_prefix=v\nrelease_asset_prefix=%s-\n' "$PACKAGE" "$REPO" "$PACKAGE"
        # A disc image is unpacked on the player's computer: .rvz and .wia by
        # `qilin extract`, the others by Dolphin's DolphinTool, which the
        # launcher downloads once; an extracted disc's folder is taken as it is.
        printf 'input=folder\ninput_noun=disc\ndolphin_images=wbfs;iso;rvz;wia;gcz;ciso\nnative_images=rvz;wia\n'
        printf 'input_hint=Choose your disc image (.wbfs, .iso, .rvz, .wia, .gcz or .ciso), or the folder you extracted the disc into (the one holding sys and either files or root, or the DATA folder inside it), or sys/main.dol inside the extracted disc. Nothing is uploaded: an .rvz or .wia image is read by this download, the others by Dolphin\x27s disc tool, which it downloads once from dolphin-emu.org.\n'
        # The disc's sys folder or its main.dol, chosen or dropped, stands for the disc's folder (the launcher
        # refused them: "That's a file, not a folder"); ADOPTING.md's input_inside.
        printf 'input_inside=sys/main.dol\n'
        printf 'identify={qilin} identify {input} --json --build {game:build}\n'
        printf 'build_time=about 10 minutes on a fast 8-core PC, half an hour or more on a slower one\n'
        printf 'compile_memory_mb=600\nbuild_space_mb=3072\ncache_mb=2048\nrun_args={input}\n'
        # "Save crash report" once the game stopped with an error, with its newest F9 capture (its data folder's).
        printf 'crash_report=1\ncrash_captures=captures\n'
        printf 'compiler=%s\n' "$3"
        if [ -n "${4:-}" ]; then printf 'compiler_args=%s\n' "$4"; fi
    } | game_txt_ends > "$kit_folder/game.txt"
    for g in $GAMES; do
        game_details "$g"
        {
            printf 'game=%s\ntitle=%s\nexe=%s%s\n' "$g" "$GAME_TITLE" "$g" "$suffix"
            printf 'build=%s\nproduct=%s\ndisc_version=%s\n' "$BUILD_TITLE" "$PRODUCT" "$DISC_VERSION"
            printf 'step.1={qilin} lift {input}/sys/main.dol -o {gen} --plans {kit}/plans --files %s --stamp {work}/lift-main.stamp\n' "$LIFT_FILES"
            printf 'step.2={qilin} lift-rel {input}/sys/main.dol --module all -o {gen}/rel --plans {kit}/plans --stamp {work}/lift-rel.stamp\n'
            printf 'ios_settings=QILIN_GAME=%s "QILIN_DISPLAY_NAME=%s" PRODUCT_NAME=%s\n' "$g" "$GAME_TITLE" "$g"
        } | game_txt_ends > "$kit_folder/games/$g.txt"
    done
}
# Windows line ends where GAME_TXT_CRLF=1.
game_txt_ends() { if [ "${GAME_TXT_CRLF:-0}" = 1 ]; then sed 's/$/\r/'; else cat; fi; }
