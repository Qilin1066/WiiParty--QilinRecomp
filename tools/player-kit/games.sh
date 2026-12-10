# The download's details for the packaging scripts (sourced): one download
# per system, for Wii Party. Everything game-specific in it comes
# from here: the README templates' @NAME@ places (fill) and kit/game.txt with
# kit/games/<game>.txt (write_game_txt), which is all the launcher knows
# about the game (tools/player-kit/launcher/ADOPTING.md). The game is built
# once the player chooses its disc, with its `qilin identify --build` title
# and its plan (data/<disc ID>/plan.tsv, installed as kit/plans/<disc
# ID>.tsv). Each release, v<X.Y.Z>, has one download per system.
REPO="Qilin1066/WiiParty--QilinRecomp"
DOWNLOAD="wiiparty"                     # game.txt's game: the download's name
TITLE="Wii Party"                       # Play <TITLE>, the window, the macOS app
PACKAGE="WiiParty--QilinRecomp"
GAMES="wiiparty"
BOOT="main.dol"

# The game's details: game_details wiiparty sets GAME_TITLE, BUILD_TITLE,
# PRODUCT, DISC_VERSION and LIFT_FILES.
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
# sys/main.dol with the game's plan, into LIFT_FILES files, and qilin lift-rel
# of every module in files/rel into gen/rel, with modules.cpp listing them, as
# CMakeLists.txt's target for the game), what a compile needs, how the game starts (<game>
# <folder>), and its iPad app's names (ios_settings: the iOS kit's Xcode
# project is one for the three).
#
# compile_memory_mb: what one compiler needs at its peak for a lifted file of
# about 5 MB of C++, which `qilin lift --files` keeps each file near, with the
# kit's cxxflags and -march=native. build_space_mb: the lifted C++ (1.15 GB,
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
        # A disc image is unpacked by the player's own Dolphin (DolphinTool),
        # which the launcher finds or is shown once; an extracted disc's
        # folder is taken as it is.
        printf 'input=folder\ninput_noun=disc\ndolphin_images=wbfs;iso;rvz;wia;gcz;ciso\n'
        printf 'input_hint=Choose your disc image (.wbfs, .iso or .rvz), which your own Dolphin unpacks: the launcher finds Dolphin, or asks you to show it where it is. Or choose the folder you extracted the disc into with Dolphin (Properties, Filesystem tab, Extract Entire Disc): the one holding sys and files, or the DATA folder inside it.\n'
        printf 'identify={qilin} identify {input} --json --build {game:build}\n'
        printf 'compile_memory_mb=1200\nbuild_space_mb=3072\ncache_mb=2048\nrun_args={input}\n'
        printf 'compiler=%s\n' "$3"
        if [ -n "${4:-}" ]; then printf 'compiler_args=%s\n' "$4"; fi
    } | game_txt_ends > "$kit_folder/game.txt"
    for g in $GAMES; do
        game_details "$g"
        {
            printf 'game=%s\ntitle=%s\nexe=%s%s\n' "$g" "$GAME_TITLE" "$g" "$suffix"
            printf 'build=%s\nproduct=%s\ndisc_version=%s\n' "$BUILD_TITLE" "$PRODUCT" "$DISC_VERSION"
            printf 'step.1={qilin} lift {input}/sys/main.dol -o {gen} --plan {kit}/plans/%s.tsv --files %s\n' "$PRODUCT" "$LIFT_FILES"
            printf 'step.2={qilin} lift-rel {input}/sys/main.dol --rel {input}/files/rel --module all -o {gen}/rel --plan {kit}/plans/%s.tsv\n' "$PRODUCT"
            printf 'ios_settings=QILIN_GAME=%s "QILIN_DISPLAY_NAME=%s" PRODUCT_NAME=%s\n' "$g" "$GAME_TITLE" "$g"
        } | game_txt_ends > "$kit_folder/games/$g.txt"
    done
}
# Windows line ends where GAME_TXT_CRLF=1.
game_txt_ends() { if [ "${GAME_TXT_CRLF:-0}" = 1 ]; then sed 's/$/\r/'; else cat; fi; }
