// SPDX-License-Identifier: MIT

// MP2K's detection in a game, for the drivers of a game that gsf finds more than one driver in.

#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "agblib/agb/rom.h"
#include "agblib/mp2k/driver.h"
#include "agblib/mp2k/game_driver.h"

namespace gsf::rip
{

struct Mp2kDetection
{
    agblib::mp2k::DriverInfo info;
    agblib::mp2k::GameRoutines routines;
};

// Finds MP2K and the driver's routines in `rom`. Returns nothing and leaves `error` empty when the game shows no sign
// of the driver. Sets `error` when its tables or its routines can't be read.
std::optional<Mp2kDetection> DetectMp2k(const agblib::agb::Rom& rom, std::string& error);

// The address of the SoundInfo that the driver's init stores at agblib::mp2k::kSoundInfoPointer, from a run of the init
// on the model of the console. Returns nothing and sets `error` when the run fails.
std::optional<uint32_t> Mp2kSoundInfo(const agblib::agb::Rom& rom, const Mp2kDetection& mp2k, std::string& error);

} // namespace gsf::rip
