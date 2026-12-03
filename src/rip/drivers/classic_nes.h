// SPDX-License-Identifier: MIT

// The set of a game of the Classic NES Series, with a NES program that a list of games describes.

#pragma once

#include <memory>
#include <span>
#include <string>

#include "agblib/agb/rom.h"
#include "agblib/classic_nes/program.h"

#include "rip/driver.h"

namespace gsf::rip
{

// FindClassicNes() with the games that `games` describes. FindClassicNes() searches agblib's.
std::unique_ptr<Driver> FindClassicNesOf(const agblib::agb::Rom& rom, std::span<const agblib::classic_nes::Game> games,
                                         std::string& error);

} // namespace gsf::rip
