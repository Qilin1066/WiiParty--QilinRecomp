// The game this executable is (game.hpp): compiled into each one with
// -DPARTY_GAME=<name in party::games>, by CMake's party_game() (and for the tests).
#include "game.hpp"

#ifndef PARTY_GAME
#error "compile with -DPARTY_GAME=wii_party"
#endif

namespace party {
const Game& game() { return games::PARTY_GAME; }
}  // namespace party
