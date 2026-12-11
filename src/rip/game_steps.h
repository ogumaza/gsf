// SPDX-License-Identifier: MIT

// The stub's operations for the steps of the game's code that agblib gives for a driver (agb::GameStep): the game's
// set-up, the same for every song, and each song's start. A driver whose starts differ by song in their routines or
// their count converts them with SongStartOperations(), and one whose songs make the same steps with
// SharedStartOperations().

#pragma once

#include <span>
#include <vector>

#include "agblib/agb/game_steps.h"

#include "rip/stub.h"

namespace gsf::rip
{

// The stub's operations for `steps`: a call for each call, and a store for each store. A step marked
// GameStep::later_start gives an operation marked Operation::later_start.
std::vector<Operation> StepOperations(std::span<const agblib::agb::GameStep> steps);

// The stub's operations for each song's start, `starts` by song: at each place in the steps, a call of each song's
// routine from a table, with each argument from a table, or a store of each song's value from a table where every
// song stores at one address with one size. A store keeps the mark GameStep::later_start. A song with fewer steps
// skips the call at the places past its last. Throws std::logic_error for a store that not every song makes there
// alike, marked or not, for a call of more than four arguments, or for a marked call.
std::vector<Operation> SongStartOperations(const std::vector<std::vector<agblib::agb::GameStep>>& starts);

// The stub's operations for a start that every song makes with the same steps, `starts` by song: StepOperations() of
// the first song's steps, with each value marked in GameStep::song_values from a table of the songs' values. Throws
// std::logic_error where `starts` is empty, or where a song's steps differ from the first song's in their count, or at
// a place in the address, the size, `later_start`, `song_values`, the count of values or a value without the mark.
std::vector<Operation> SharedStartOperations(const std::vector<std::vector<agblib::agb::GameStep>>& starts);

} // namespace gsf::rip
