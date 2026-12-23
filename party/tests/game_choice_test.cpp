// Which description a lifted build gets (game.hpp's choose_game, party/games/all.cpp): by
// main.dol's SHA-256, then its SHA-1, then the disc's ID and revision; any other build of the
// game unchecked, with its own start-up addresses, its disc's region and that region's
// languages, and every address only the supported build has left out. And the regions.
#include <cstdio>
#include <cstring>
#include <string_view>

#include "game.hpp"

namespace {

int failures = 0;
#define CHECK(cond)                                                                \
    do {                                                                           \
        if (!(cond)) {                                                             \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                            \
        }                                                                          \
    } while (0)

using namespace party;

bool same(const char* a, const char* b) { return std::strcmp(a, b) == 0; }

LiftedBuildView lifted(const char* sha256, const char* sha1, const char* id, unsigned revision, BootAddresses boot = {}) {
    return {sha256, sha1, id, revision, boot};
}

void test_supported() {
    const Game& wp = games::wii_party;
    const BootAddresses& b = wp.main_program().boot;
    // The supported main.dol, with what the lift found agreeing (or not found): its own description.
    GameChoice c = choose_game(wp, lifted(wp.main_program().sha256, "", "SUPE01", 0, b));
    CHECK(c.game == &wp && c.problem.empty() && c.game->standing == Standing::supported);
    c = choose_game(wp, lifted(wp.main_program().sha256, "", "SUPE01", 0));
    CHECK(c.game == &wp && c.problem.empty());
    // Wii Party's start-up has no DBInit (its __start calls OSInit there): none found agrees.
    CHECK(b.db_init == 0 && b.os_init != 0);
    // The lift found main elsewhere: said, by name.
    BootAddresses moved = b;
    moved.main += 4;
    c = choose_game(wp, lifted(wp.main_program().sha256, "", "SUPE01", 0, moved));
    CHECK(c.game == &wp && std::string_view(c.problem).find("main") != std::string_view::npos);
    CHECK(std::string_view(c.problem).find("party/games/SUPE01.cpp") != std::string_view::npos);
}

void test_unchecked() {
    const Game& wp = games::wii_party;
    const BootAddresses found{.stack_top = 1, .sda_base = 2, .sda2_base = 3, .rom_copy_info = 4, .bss_init_info = 5, .init_user = 6,
                              .main = 7, .exit = 8, .db_init = 0, .os_init = 10};
    // A European disc: its ID, region and languages, its own start-up; nothing only the USA disc has.
    GameChoice c = choose_game(wp, lifted("dd", "ee", "SUPP01", 0, found));
    CHECK(c.problem.empty() && c.game->standing == Standing::unchecked && c.game != &wp);
    CHECK(same(c.game->id, "SUPP01") && c.game->revision == 0 && same(c.game->region, "Europe") && same(c.game->exe, "wiiparty"));
    CHECK(c.game->languages.size() == 6 && c.game->languages[0] == 1 && c.game->languages[1] == 2);
    CHECK(same(c.game->title, wp.title) && same(c.game->plan, wp.plan) && c.game->sdk == wp.sdk);
    const Program& p = c.game->main_program();
    CHECK(same(p.sha256, "dd") && same(p.sha1, "ee") && p.boot.stack_top == 1 && p.boot.os_init == 10 && p.boot.known());
    CHECK(p.gx_load_pos_mtx_imm == 0 && p.kpad.base == 0 && p.matrix_sites.empty() && p.hooks.empty() && p.wenc_get_encode_data == 0 &&
          p.camera_set_perspective == 0);
    // The supported build's ID and revision with another main.dol (a modified one): unchecked too, the USA's languages.
    c = choose_game(wp, lifted("ff", "", "SUPE01", 0, found));
    CHECK(c.game->standing == Standing::unchecked && same(c.game->region, "USA"));
    CHECK(c.game->languages.size() == wp.languages.size() && c.game->languages[0] == wp.languages[0]);
    // Another revision of the USA disc.
    c = choose_game(wp, lifted("gg", "", "SUPE01", 1, found));
    CHECK(c.game->standing == Standing::unchecked && c.game->revision == 1);
    // Japan's and Korea's.
    c = choose_game(wp, lifted("hh", "", "SUPJ01", 0, found));
    CHECK(same(c.game->region, "Japan") && c.game->languages.size() == 1 && c.game->languages[0] == 0);
    c = choose_game(wp, lifted("ii", "", "SUPK01", 0, found));
    CHECK(same(c.game->region, "Korea") && c.game->languages.size() == 1 && c.game->languages[0] == 9);
    // What the lift didn't find stays unknown (start_game says so).
    c = choose_game(wp, lifted("jj", "", "SUPP01", 0));
    CHECK(!c.game->main_program().boot.known());
}

void test_regions() {
    CHECK(area_of("SUPE01") == Area::usa && area_of("SUPP01") == Area::europe && area_of("SUPJ01") == Area::japan);
    CHECK(area_of("SUPK01") == Area::korea && area_of("SUPD01") == Area::europe && area_of("SUPU01") == Area::europe);
    CHECK(area_languages(Area::usa).size() == 3 && area_languages(Area::europe).size() == 6);
    // Every description, the supported build first.
    CHECK(all_games().size() == 1 && all_games()[0] == &games::wii_party);
    for (const Game* g : all_games()) CHECK(!g->languages.empty() && g->programs.size() >= 1 && g->standing == Standing::supported);
    // A program without lifted code (these tests): the supported build's description.
    CHECK(&game() == &games::wii_party && game_problem().empty());
}

}  // namespace

int main() {
    test_supported();
    test_unchecked();
    test_regions();
    if (failures) {
        std::fprintf(stderr, "%d checks failed\n", failures);
        return 1;
    }
    std::printf("game_choice_test: all checks passed\n");
    return 0;
}
