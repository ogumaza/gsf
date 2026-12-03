// SPDX-License-Identifier: MIT

// The stream player of Kingdom Hearts: Chain of Memories. It plays the ending song from a stream in the cartridge
// (agblib/chain_of_memories/stream.h). The one song is number 1.
//
// The stub calls the game's start. The start decodes the first frames and starts the sound. The handler of the vertical
// blank calls the game's tick and MP2K's m4aSoundVSync, and the main loop calls the game's poll. The game's handler of
// the vertical blank is a pointer. Its routine for the song calls the tick and not m4aSoundVSync, and its default
// routine calls m4aSoundVSync and not the tick. The stop of the song sets it back to the default routine. The stub's
// handler calls both, and each does nothing while the other plays. The byte `playing` gates the tick and the poll. The
// ident of MP2K's SoundInfo gates m4aSoundVSync. MP2K's init, a part of the stop, sets that ident.
//
// The scene's code stops the song before the stream ends. After the game's frames of the song, the stub stores 0 to
// `playing`, as the poll does at the end of a stream, and calls the game's stop. The stop runs MP2K's init and
// m4aSoundVSyncOn. The two start MP2K's DMAs. Without m4aSoundVSync, the DMAs run on past MP2K's buffer, and the stub
// plays full-scale noise. Each stream ends in garbage at full scale. The game never plays it.

#include "rip/drivers/chain_of_memories.h"

#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "agblib/agb/gba.h"
#include "agblib/agb/sound_registers.h"
#include "agblib/agb/system.h"
#include "agblib/chain_of_memories/game.h"
#include "agblib/chain_of_memories/stream.h"
#include "agblib/mp2k/game_driver.h"

#include "rip/drivers/mp2k.h"

namespace gsf::rip
{
namespace
{

namespace chain_of_memories = agblib::chain_of_memories;

constexpr const char* kName = "the stream player of Kingdom Hearts: Chain of Memories";

// SOUNDBIAS: the BIOS's level, 0x200, with the rate of 8 bits at 65,536 Hz (bit 14).
constexpr uint32_t kSoundBias = 0x4200;

// The frames that the stub's call of the start spans before the main loop's first pass ends, seen in mGBA: the start
// decodes four frames of the stream. The game's count of the frames to the stop includes them.
constexpr uint32_t kStartFrames = 2;

class ChainOfMemoriesStream : public Driver
{
public:
    ChainOfMemoriesStream(chain_of_memories::DriverInfo info, const StreamMp2k& mp2k)
        : info_(std::move(info)), mp2k_(mp2k)
    {
    }

    std::string Name() const override
    {
        return kName;
    }

    const std::vector<std::string>& Log() const override
    {
        return info_.log;
    }

    int SongCount() const override
    {
        return 2;
    }

    bool HasSong(int song) const override
    {
        return song == 1;
    }

    StubPlan Plan() const override
    {
        const chain_of_memories::GameRoutines& r = info_.game.routines;

        // The SoundInfo as the game's boot leaves it, but without its ident. m4aSoundVSync then reads the work memory
        // and returns, whatever a player left there. The last store makes the game's handler pointer lead to the word
        // that the game keeps the handler in.
        StubPlan plan;
        plan.start = ChainOfMemoriesSetUp(chain_of_memories::kWaitCnt);
        plan.start.push_back(Operation::Store(agblib::mp2k::kSoundInfoPointer, {mp2k_.sound_info}, 4));
        plan.start.push_back(Operation::Store(mp2k_.sound_info, {0}, 4));
        plan.start.push_back(Operation::Store(info_.handler_word, {info_.handler}, 4));
        plan.start.push_back(Operation::Call(r.start));

        plan.interrupts = kIrqVblank;
        plan.handlers = {{kIrqVblank, {Operation::Call(r.tick), Operation::Call(mp2k_.vsync | 1)}}};
        plan.frame = {Operation::Call(r.poll)};
        plan.timed.passes = info_.game.stop_frames - kStartFrames;
        plan.timed.operations = {Operation::Store(info_.playing, {0}, 1), Operation::Call(r.stop)};

        return plan;
    }

    // The player's code, the whole stream and the rate table. The model's run reads the code that the stop calls
    // elsewhere, and MP2K's m4aSoundVSync.
    void CompleteReads(std::vector<uint8_t>& reads) const override
    {
        const uint32_t start = info_.game.routines.start & ~1u;
        MarkSpan(reads, {start, info_.decoder_end - start});
        MarkSpan(reads, {info_.stream.address, info_.stream.end - info_.stream.address});
        MarkSpan(reads, {info_.rate_table, info_.rate_table_end - info_.rate_table});
    }

    // The song ends with the stub's stop: the game's frames, from the stub's call of the start at its first frame.
    std::optional<xsflib::rip::Timing> SongTiming(int song) const override
    {
        if (!HasSong(song))
        {
            return std::nullopt;
        }

        xsflib::rip::Timing timing;
        timing.length_ms = std::llround(info_.game.stop_frames * 1000.0 / agblib::agb::kFrameRate);

        return timing;
    }

private:
    chain_of_memories::DriverInfo info_;
    StreamMp2k mp2k_;
};

} // namespace

std::vector<Operation> ChainOfMemoriesSetUp(uint16_t waitcnt)
{
    return {Operation::Store(agblib::agb::kRegSoundBias, {kSoundBias}, 2),
            Operation::Store(agblib::agb::kRegWaitCnt, {waitcnt}, 2)};
}

std::unique_ptr<Driver> MakeChainOfMemoriesStream(chain_of_memories::DriverInfo info, const StreamMp2k& mp2k)
{
    return std::make_unique<ChainOfMemoriesStream>(std::move(info), mp2k);
}

std::unique_ptr<Driver> FindChainOfMemoriesStream(const agblib::agb::Rom& rom, std::string& error)
{
    chain_of_memories::DriverInfo info;
    if (!chain_of_memories::DetectDriver(rom, info, error))
    {
        return nullptr;
    }

    const std::optional<Mp2kDetection> mp2k = DetectMp2k(rom, error);
    if (!mp2k)
    {
        if (error.empty())
        {
            error = std::string(kName) + ": the game has no MP2K";
        }

        return nullptr;
    }

    const std::optional<uint32_t> sound_info = Mp2kSoundInfo(rom, *mp2k, error);
    if (!sound_info)
    {
        return nullptr;
    }

    info.log.push_back("m4aSoundVSync at " + agblib::agb::Hex(mp2k->routines.vsync) + ", the SoundInfo at " +
                       agblib::agb::Hex(*sound_info));

    return MakeChainOfMemoriesStream(std::move(info), {mp2k->routines.vsync, *sound_info});
}

} // namespace gsf::rip
