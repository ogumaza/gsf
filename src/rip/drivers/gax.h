// SPDX-License-Identifier: MIT

// The profiles of the games with Shin'en's GAX Sound Engine that gsf rips, and the plan of the stub for a profile.

#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include "agblib/agb/game_steps.h"
#include "agblib/gax/driver.h"

#include "rip/stub.h"

namespace gsf::rip
{

// A copy that the game's start-up code makes: bytes of the cartridge to RAM.
struct StartUpCopy
{
    uint32_t source = 0;
    uint32_t destination = 0;
    uint32_t size = 0;
};

// What a game's code does around the library that the rip requires and agblib's profile of the game doesn't give. The
// routines are Thumb code, with bit 0 clear.
struct GaxProfile
{
    std::string_view code = {};
    uint8_t version = 0;
    uint32_t init = 0; // the library's init in the game's copy, as detection finds it

    std::vector<StartUpCopy> copies; // what the start-up code copies in ARM code, in order
    uint16_t waitcnt = 0;            // WAITCNT as the game's code sets it before its first song, or 0 where it doesn't
    uint32_t workspace = 0;          // the RAM that the game gives the library
    uint32_t workspace_size = 0;     // its size, or 0 where `estimate` sets it
    uint32_t estimate = 0;           // the library's routine that stores the size that a song requires: r0 = params
    bool play_in_handler = false;    // the game's interrupt handler calls play, after the interrupt routine
};

// The profile of the game with the game code `code` and the software version `version`, whose copy of the library has
// its init at `init`, or null for a game that no profile covers.
const GaxProfile* FindGaxProfile(std::string_view code, uint8_t version, uint32_t init);

// The game's set-up of the library and start of `song`: agblib's steps (agblib::gax::StartSteps()) on the song's
// entry, the address that the game passes to init, with the settings that agblib's profile gives the song, the game's
// RAM for the library and its size, and the call that sets the size before init. `info` has the routines of the game's
// copy. Throws std::invalid_argument as StartSteps() does.
std::vector<agblib::agb::GameStep> GaxSongSteps(const agblib::gax::DriverInfo& info, const GaxProfile& profile,
                                                const agblib::gax::Song& song);

// The plan of the stub for the songs of `info` with `profile`: the start-up code's WAITCNT and copies, then each song's
// steps from tables. The vertical blank runs the interrupt routine, then play where the game's handler calls it, or
// else the main loop calls play after the store of the rise in agblib's profile (agblib::gax::RisingVolumes()).
StubPlan GaxPlan(const agblib::gax::DriverInfo& info, const GaxProfile& profile);

} // namespace gsf::rip
