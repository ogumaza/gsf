// SPDX-License-Identifier: MIT

// am3's movie player, the player of the movies of Kingdom Hearts: Chain of Memories (agblib/am3/movie.h). Its songs
// are the movies' sound, numbered as the game numbers its movies, from 1.
//
// The stub makes the set-up of the game's movie mode: WAITCNT, the two heaps, the player's init with the heaps'
// allocators, and the open of the song's movie. It first sets SOUNDBIAS's rate as the tick sets it at each vertical
// blank of the sound. The game set that rate at its boot, and a player's rate then doesn't change when the sound
// starts. With the interrupts on, it calls play, which returns after the movie's last frame, then close. The handler of
// the vertical blank calls the tick. The stub passes play no routine to call after each frame: the game's routine skips
// the movie on a key.
//
// The model runs no interrupts, and play would wait forever for its first frame. A stand-in for play makes its calls
// (am3::PlayMovie()), and runs the tick wherever the wait says that the next frame isn't due. It plays the whole movie
// in the first frame of the run.

#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "agblib/am3/game_driver.h"
#include "agblib/am3/movie.h"

#include "rip/driver.h"

namespace gsf::rip
{
namespace
{

namespace am3 = agblib::am3;

// How far after the highest routine that the stub or play calls the player's code reaches: its helpers of arithmetic
// and its copies, which end 0x1B90 bytes after it in Kingdom Hearts: Chain of Memories.
constexpr uint32_t kCodeTail = 0x2000;

// SOUNDBIAS: the BIOS's level, 0x200, with the rate that the tick sets, 8 bits at 65,536 Hz (bit 14).
constexpr uint32_t kSoundBias = 0x4200;

// The time that the stub's open of a movie and its close after the last frame add to the movie's length. In mGBA, the
// sound of each of Kingdom Hearts: Chain of Memories' movies starts at the stub's frame 6 or 7, and stops 2 frames
// after the movie's length: 8 or 9 frames, up to 151 ms.
constexpr long long kOpenAndCloseMs = 200;

// How far after the highest of the game's heap routines that they reach.
constexpr uint32_t kHeapCodeTail = 0x100;

class Am3Driver : public Driver
{
public:
    explicit Am3Driver(am3::DriverInfo info) : info_(std::move(info))
    {
    }

    std::string Name() const override
    {
        return "am3's movie player";
    }

    const std::vector<std::string>& Log() const override
    {
        return info_.log;
    }

    int SongCount() const override
    {
        return int(info_.movies.size()) + 1;
    }

    bool HasSong(int song) const override
    {
        return song >= 1 && song < SongCount();
    }

    StubPlan Plan() const override
    {
        const am3::Game& game = info_.game;
        std::vector<uint32_t> movies = {0};
        movies.insert(movies.end(), game.movies.begin(), game.movies.end());

        StubPlan plan;
        plan.start.push_back(Operation::Store(agblib::agb::kRegSoundBias, {kSoundBias}, 2));
        plan.start.push_back(Operation::Store(agblib::agb::kRegWaitCnt, {game.waitcnt}, 2));
        for (const am3::Heap& heap : game.heaps)
        {
            plan.start.push_back(Operation::Call(heap.init, {{heap.start}, {heap.size}}));
        }

        plan.start.push_back(Operation::Call(game.routines.init, Constants(game.allocators)));
        plan.start.push_back(Operation::Call(game.routines.open, {SongTable(movies)}));
        plan.interrupts = kIrqVblank;
        plan.handlers = {{kIrqVblank, {Operation::Call(game.routines.tick)}}};
        plan.once = {Operation::Call(game.routines.play, {{0}, {0}}), Operation::Call(game.routines.close)};
        return plan;
    }

    void PrepareModel(ModelRun& run) const override
    {
        run.on_call = [game = info_.game.routines, routines = info_.play](agblib::agb::System& gba, uint32_t routine)
        {
            if (routine != game.play)
            {
                return false;
            }

            am3::PlayMovie(gba, routines, game.tick);
            return true;
        };
    }

    // The player's code, from init, the lowest routine that the stub calls, to its helpers after the routines that
    // play calls. The console can take branches that the model doesn't, such as play's wait. The game's heap code
    // gets a span of its own.
    void CompleteReads(std::vector<uint8_t>& reads) const override
    {
        const am3::GameRoutines& g = info_.game.routines;
        const am3::PlayRoutines& p = info_.play;
        MarkCodeSpan(reads,
                     {g.init, g.open, g.play, g.close, g.tick, p.size, p.draw, p.next, p.start_sound, p.sound_kind,
                      p.wait, p.sound_bytes, p.sound_space, p.decode_sound, p.commit, p.more_sound},
                     kCodeTail);
        const std::array<uint32_t, 4>& a = info_.game.allocators;
        MarkCodeSpan(reads, {info_.game.heaps[0].init, info_.game.heaps[1].init, a[0], a[1], a[2], a[3]},
                     kHeapCodeTail);
    }

    // The sound starts after the open, and ends at the close, after the movie's last frame: the movie's length after
    // the start, and kOpenAndCloseMs more.
    std::optional<xsflib::rip::Timing> SongTiming(int song) const override
    {
        if (!HasSong(song))
        {
            return std::nullopt;
        }

        xsflib::rip::Timing timing;
        timing.length_ms = std::llround(info_.movies[size_t(song - 1)].LengthMs()) + kOpenAndCloseMs;
        return timing;
    }

private:
    am3::DriverInfo info_;
};

} // namespace

std::unique_ptr<Driver> FindAm3(const agblib::agb::Rom& rom, std::string& error)
{
    am3::DriverInfo info;
    if (!am3::DetectDriver(rom, info, error))
    {
        return nullptr;
    }

    return std::make_unique<Am3Driver>(std::move(info));
}

} // namespace gsf::rip
