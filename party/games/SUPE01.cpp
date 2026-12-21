// Wii Party (USA), disc SUPE01 revision 0: the description the runtime reads
// (game.hpp). Addresses are found by reading the game's own code; docs/runtime.md
// says how and where to add them.
#include "game.hpp"

namespace party::games {

namespace {

constexpr uint8_t kLanguages[] = {1, 3, 4};  // English, French, Spanish

constexpr Program kPrograms[] = {
    {
        .name = "main",
        .dol = "sys/main.dol",
        .sha256 = "f8f46694f942ded88fa6952ca5f93701100d304d63407978d4c700c1bdceab6c",
        // entry 80004050; text1 800070E0 + 1,924,896 B; BSS 80231980 + 814,728 B
        // From __start (80004050), __init_registers (80004210) and __init_data (800042A0).
        // Its __start calls OSInit (80135E00) where older SDKs call DBInit: there is no DBInit.
        .boot = {.stack_top = 0x80308808u, .sda_base = 0x802FD440u, .sda2_base = 0x802FE900u,
                 .rom_copy_info = 0x80006678u, .bss_init_info = 0x800066FCu, .init_user = 0x801435E0u,
                 .main = 0x800070E0u, .exit = 0x80143650u, .db_init = 0, .os_init = 0x80135E00u},
        // Natively, writing the same bytes (the plan replaces it); no call sites tagged yet, so no
        // pictures between frames.
        .camera_set_perspective = 0x800E9410u,
        .gx_load_pos_mtx_imm = 0x80154D30u,
    },
};

}  // namespace

const Game wii_party = {
    .id = "SUPE01",
    .revision = 0,
    .exe = "wiiparty",
    .title = "Wii Party",
    .region = "USA",
    .plan = "data/SUPE01/plan.tsv",
    .sdk = Sdk::rvl_2009,
    .languages = kLanguages,
    .programs = kPrograms,
};

}  // namespace party::games
