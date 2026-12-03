// SPDX-License-Identifier: MIT

// The emulator of the NES in the games of the Classic NES Series (agblib/classic_nes). The songs and the sound
// effects are the requests of the sound driver in the NES program. A request's number is its place in agblib's list.
// agblib says which requests are songs.
//
// The stub boots the game (BuildBootStub()). It does the work of the game's entry code, and puts a hook in the loader
// that the game unpacks. At each exit of the loader, the hook writes the player over places of the NES program in
// the work memory. The loader unpacks the NES program before its last exit, or its only one. The emulator, the NES
// program's reset code, its sound driver and the synthesis of the sound then run as in the game. The player replaces
// the NES game: the reset code ends with the store of the song's request, and of the state of the game where the music
// depends on it. The handler of the NMI calls the sound driver alone. In a game of the Disk System, the player is in
// the emulator's copy of the disk. It loads the song's files from there with the Disk System's BIOS, then stores the
// request.
//
// The model of the console doesn't run the emulator: it has no interrupts, timers or display. The set keeps the content
// of the cartridge whole. The lengths come from a run of the patched NES program on agblib's model of the NES.

#include "rip/drivers/classic_nes.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "agblib/agb/gba.h"
#include "agblib/agb/rom.h"
#include "agblib/classic_nes/boot.h"
#include "agblib/classic_nes/build.h"
#include "agblib/classic_nes/player_patch.h"
#include "agblib/classic_nes/program.h"
#include "xsflib/rip/length.h"

#include "rip/driver.h"
#include "rip/rip.h"
#include "rip/stub.h"

namespace gsf::rip
{
namespace
{

namespace nes = agblib::classic_nes;

constexpr char kName[] = "the Classic NES Series emulator";

// The timing of a song from its run on the NES program: two passes of its loop and a fade, or its end. Returns nothing
// for a song with neither. A tick is a frame.
std::optional<xsflib::rip::Timing> TimingOf(const nes::SongTicks& song)
{
    const double frame_ms = 1000.0 / agblib::agb::kFrameRate;
    if (song.silent)
    {
        xsflib::rip::Timing timing;
        timing.silent = true;
        return timing;
    }

    if (song.end)
    {
        return xsflib::rip::EndAt(*song.end, frame_ms);
    }

    if (song.loop_start && song.loop_ticks)
    {
        const uint64_t ticks = *song.loop_start + uint64_t{xsflib::rip::kLengthLoops} * *song.loop_ticks;
        return xsflib::rip::PassesAt(ticks, *song.loop_ticks, frame_ms, kFadeMs);
    }

    return std::nullopt;
}

class ClassicNesDriver : public Driver
{
public:
    ClassicNesDriver(nes::Build build, nes::Game game, std::vector<uint8_t> program, std::span<const uint8_t> clips)
        : build_(std::move(build)),
          game_(std::move(game)),
          program_(std::move(program)),
          clips_(clips),
          requests_(nes::RequestsOf(game_.requests))
    {
        const auto is_song = [](const nes::Request& r)
        {
            return r.song;
        };
        const auto songs = std::count_if(requests_.begin(), requests_.end(), is_song);
        log_.push_back("loader at " + agblib::agb::Hex(build_.loader) + " from " +
                       agblib::agb::Hex(build_.loader_source) + ", exit at " + agblib::agb::Hex(build_.hook.exit));
        log_.push_back(std::to_string(songs) + " songs, " + std::to_string(SongCount() - songs) + " sound effects");
    }

    std::string Name() const override
    {
        return kName;
    }

    const std::vector<std::string>& Log() const override
    {
        return log_;
    }

    int SongCount() const override
    {
        return int(requests_.size());
    }

    bool HasSong(int song) const override
    {
        return HasRequest(song) && requests_[size_t(song)].song;
    }

    bool HasEffect(int song) const override
    {
        return HasRequest(song) && !requests_[size_t(song)].song;
    }

    // The stub comes from ReadyStub(). The model runs nothing.
    StubPlan Plan() const override
    {
        return {};
    }

    std::optional<Stub> ReadyStub(uint32_t address) const override
    {
        return BuildBootStub(PlanOfBoot(), address);
    }

    // The packed NES program, the packed emulator, the emulator's code and the clips of the Disk System's sound channel
    // are all content, and the emulator reads them as it runs. The filler and the copies of the content after its end
    // are never read: only the game's read of the joypad compares them with the content, and the player doesn't read
    // the joypad.
    void CompleteReads(std::vector<uint8_t>& reads) const override
    {
        for (const nes::ContentSpan& span : game_.content)
        {
            MarkSpan(reads, {agblib::agb::kRomBase + span.start, span.end - span.start});
        }
    }

    std::optional<xsflib::rip::Timing> SongTiming(int song) const override
    {
        const std::optional<nes::SongTicks> ticks = TicksOf(song);

        return ticks ? TimingOf(*ticks) : std::nullopt;
    }

    std::optional<StartMark> MarkOfStart(int song) const override
    {
        std::optional<nes::SongTicks> ticks = TicksOf(song);
        if (!ticks)
        {
            return std::nullopt;
        }

        return StartMark{game_.ram, std::move(ticks->first_ram),
                         nes::FramesBeforeFirstTick(game_, requests_[size_t(song)])};
    }

private:
    // Whether `song` is the number of a request.
    bool HasRequest(int song) const
    {
        return song >= 0 && song < SongCount();
    }

    // The run of song `song`, or nothing for a song that the NES program can't run.
    std::optional<nes::SongTicks> TicksOf(int song) const
    {
        if (!HasRequest(song))
        {
            return std::nullopt;
        }

        try
        {
            return nes::InspectSong(game_, program_, requests_[size_t(song)], clips_);
        }
        catch (const std::runtime_error&)
        {
            return std::nullopt;
        }
    }

    // The player of song 0, and for each song a record of the bytes of its player that differ from song to song. The
    // hook writes them into the player.
    BootPlan PlanOfBoot() const
    {
        BootPlan plan;
        plan.loader_source = build_.loader_source;
        plan.loader = build_.loader;
        // The entry code's table sets r0 and r1 too, to the loader's source and address. The stub sets them by itself.
        for (const nes::RegisterValue& value : build_.registers)
        {
            if (value.reg >= kFirstPlanRegister)
            {
                plan.registers.push_back({value.reg, value.value});
            }
        }

        if (build_.hook.exit_word)
        {
            plan.loader_words = {{build_.hook.exit, build_.hook.exit_word}};
        }

        plan.hook_word = build_.hook.address_word;
        plan.exit_instruction = build_.hook.exit_instruction;
        plan.continuation = build_.hook.continuation;

        for (nes::PatchBytes& patch : nes::PlayerPatchOf(game_, requests_.front()))
        {
            plan.patches.push_back({patch.address, std::move(patch.bytes)});
        }

        plan.song_bytes = nes::SongBytesOf(game_);
        for (const nes::Request& request : requests_)
        {
            plan.songs.push_back(nes::SongRecordOf(game_, request, plan.song_bytes));
        }

        return plan;
    }

    nes::Build build_;
    nes::Game game_;
    std::vector<uint8_t> program_;
    std::span<const uint8_t> clips_;
    std::vector<nes::Request> requests_;
    std::vector<std::string> log_;
};

} // namespace

std::unique_ptr<Driver> FindClassicNesOf(const agblib::agb::Rom& rom, std::span<const nes::Game> games,
                                         std::string& error)
{
    nes::Build build;
    if (!nes::ReadBuild(rom, build, error))
    {
        return nullptr;
    }

    const nes::Game* game = nes::FindGame(rom, games);
    if (!game)
    {
        error = NoProfileError(kName, rom.GameCode() + " (version " + std::to_string(rom.Version()) + ")");
        return nullptr;
    }

    try
    {
        std::vector<uint8_t> program = nes::ProgramOf(*game, nes::Boot(rom, build).ewram);
        return std::make_unique<ClassicNesDriver>(std::move(build), *game, std::move(program),
                                                  nes::ClipsOf(*game, rom));
    }
    catch (const std::runtime_error& e)
    {
        error = std::string(kName) + ": " + e.what();
        return nullptr;
    }
}

std::unique_ptr<Driver> FindClassicNes(const agblib::agb::Rom& rom, std::string& error)
{
    return FindClassicNesOf(rom, nes::Games(), error);
}

} // namespace gsf::rip
