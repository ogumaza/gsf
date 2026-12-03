// SPDX-License-Identifier: MIT

// What the drivers of Kingdom Hearts: Chain of Memories share, and the driver of its stream player by what it found.

#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "agblib/chain_of_memories/stream.h"

#include "rip/driver.h"
#include "rip/stub.h"

namespace gsf::rip
{

// The first steps of a plan: SOUNDBIAS with the rate that the game set at its boot, and WAITCNT. A player's rate then
// doesn't change when the sound starts.
std::vector<Operation> ChainOfMemoriesSetUp(uint16_t waitcnt);

// What the plan of the stream player takes from MP2K: m4aSoundVSync (Thumb) and the address of the SoundInfo.
struct StreamMp2k
{
    uint32_t vsync = 0;
    uint32_t sound_info = 0;
};

// The driver of the stream player that agblib's detection found.
std::unique_ptr<Driver> MakeChainOfMemoriesStream(agblib::chain_of_memories::DriverInfo info, const StreamMp2k& mp2k);

} // namespace gsf::rip
