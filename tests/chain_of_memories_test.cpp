// SPDX-License-Identifier: MIT

// Tests of the driver of the stream player of Kingdom Hearts: Chain of Memories (rip/drivers/chain_of_memories.h): the
// plan of its stub, the length of the song, the bytes of the cartridge that a set keeps, and the sets of the game's
// releases.

#include "rip/drivers/chain_of_memories.h"

#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "agblib/agb/gba.h"
#include "agblib/agb/sound_registers.h"
#include "agblib/chain_of_memories/stream.h"
#include "agblib/mp2k/game_driver.h"
#include "xsflib/rip/length.h"
#include "xsflib/testing/check.h"

#include "rip/driver.h"
#include "rip/stub.h"

namespace
{

using gsf::rip::Driver;
using gsf::rip::Operation;
using gsf::rip::StubPlan;

constexpr uint32_t kStart = 0x08001001;
constexpr uint32_t kPoll = 0x08001101;
constexpr uint32_t kTick = 0x08001201;
constexpr uint32_t kStop = 0x08001301;
constexpr uint32_t kVsync = 0x08001400;
constexpr uint32_t kSoundInfo = 0x02004000;
constexpr uint32_t kPlaying = 0x02006000;
constexpr uint32_t kHandler = 0x03006C70;
constexpr uint32_t kHandlerWord = 0x03006C5C;
constexpr uint32_t kStopFrames = 17891;

// The player as agblib's detection gives it.
std::unique_ptr<Driver> MakeDriver()
{
    agblib::chain_of_memories::DriverInfo info;
    info.game.routines = {kStart, kPoll, kTick, kStop};
    info.game.stop_frames = kStopFrames;
    info.stream = {0x08010000, 0x08012000, 4};
    info.rate_table = 0x08003000;
    info.rate_table_end = 0x08003040;
    info.playing = kPlaying;
    info.handler = kHandler;
    info.handler_word = kHandlerWord;
    info.decoder = 0x08002001;
    info.decoder_end = 0x08002084;

    return gsf::rip::MakeChainOfMemoriesStream(info, {kVsync, kSoundInfo});
}

// Whether `operation` is a store of `value` to `address`, of `size` bytes.
bool IsStore(const Operation& operation, uint32_t address, uint32_t value, uint32_t size)
{
    return operation.kind == Operation::Kind::kStore && operation.address == address && operation.size == size &&
           operation.values.size() == 1 && operation.values[0].constant == value;
}

bool IsCall(const Operation& operation, uint32_t routine)
{
    return operation.kind == Operation::Kind::kCall && operation.address == routine && operation.values.empty();
}

void TestPlan()
{
    const StubPlan plan = MakeDriver()->Plan();

    // SOUNDBIAS and WAITCNT, then the three stores of state, then the game's start.
    XSFLIB_REQUIRE(plan.start.size() == 6);
    XSFLIB_CHECK(IsStore(plan.start[0], agblib::agb::kRegSoundBias, 0x4200, 2));
    XSFLIB_CHECK(IsStore(plan.start[1], 0x04000204, 0x45B7, 2));
    XSFLIB_CHECK(IsStore(plan.start[2], agblib::mp2k::kSoundInfoPointer, kSoundInfo, 4));
    XSFLIB_CHECK(IsStore(plan.start[3], kSoundInfo, 0, 4));
    XSFLIB_CHECK(IsStore(plan.start[4], kHandlerWord, kHandler, 4));
    XSFLIB_CHECK(IsCall(plan.start[5], kStart));

    // The vertical blank runs the tick, then m4aSoundVSync as Thumb code. The main loop runs the poll.
    XSFLIB_REQUIRE(plan.handlers.size() == 1 && plan.handlers[0].operations.size() == 2);
    XSFLIB_CHECK(plan.handlers[0].interrupt == gsf::rip::kIrqVblank);
    XSFLIB_CHECK(IsCall(plan.handlers[0].operations[0], kTick));
    XSFLIB_CHECK(IsCall(plan.handlers[0].operations[1], kVsync | 1));
    XSFLIB_REQUIRE(plan.frame.size() == 1);
    XSFLIB_CHECK(IsCall(plan.frame[0], kPoll));

    // The stop comes at the game's frame. The start spans two frames before the first pass.
    XSFLIB_CHECK(plan.timed.passes == kStopFrames - 2);
    XSFLIB_REQUIRE(plan.timed.operations.size() == 2);
    XSFLIB_CHECK(IsStore(plan.timed.operations[0], kPlaying, 0, 1));
    XSFLIB_CHECK(IsCall(plan.timed.operations[1], kStop));
}

void TestSong()
{
    const std::unique_ptr<Driver> driver = MakeDriver();

    XSFLIB_CHECK(driver->SongCount() == 2 && !driver->HasSong(0) && driver->HasSong(1));
    XSFLIB_CHECK(driver->Name() == "the stream player of Kingdom Hearts: Chain of Memories");

    const std::optional<xsflib::rip::Timing> timing = driver->SongTiming(1);
    XSFLIB_REQUIRE(timing.has_value());
    XSFLIB_CHECK(timing->length_ms == std::llround(kStopFrames * 1000.0 / agblib::agb::kFrameRate));
    XSFLIB_CHECK(timing->fade_ms == 0);
    XSFLIB_CHECK(!driver->SongTiming(0).has_value() && !driver->SongTiming(2).has_value());
}

void TestReads()
{
    std::vector<uint8_t> reads(0x20000);
    MakeDriver()->CompleteReads(reads);

    // The player's code from its start to the decoder's end, the stream and the rate table, and nothing beside them.
    XSFLIB_CHECK(reads[0x1000] && reads[0x2083] && !reads[0x0FFF] && !reads[0x2084]);
    XSFLIB_CHECK(reads[0x10000] && reads[0x11FFF] && !reads[0xFFFF] && !reads[0x12000]);
    XSFLIB_CHECK(reads[0x3000] && reads[0x303F] && !reads[0x2FFF] && !reads[0x3040]);
}

void TestReleases()
{
    const std::vector<std::string> sets = {"Music", "Movies", "Ending"};
    XSFLIB_CHECK(gsf::rip::SetsOfGame("B8CE") == sets);
    XSFLIB_CHECK(gsf::rip::SetsOfGame("B8CJ") == sets);
    XSFLIB_CHECK(gsf::rip::NoteOfGame("B8CE").empty() && gsf::rip::NoteOfGame("B8CJ").empty());

    // The European release has no ending song, and its rip says so.
    XSFLIB_CHECK(gsf::rip::SetsOfGame("B8CP") == (std::vector<std::string>{"Music", "Movies"}));
    XSFLIB_CHECK(gsf::rip::NoteOfGame("B8CP").find("ending song") != std::string::npos);
    XSFLIB_CHECK(gsf::rip::SetsOfGame("ZZZE").empty() && gsf::rip::NoteOfGame("ZZZE").empty());
}

} // namespace

int main()
{
    TestPlan();
    TestSong();
    TestReads();
    TestReleases();

    return xsflib::testing::Summary("chain_of_memories");
}
