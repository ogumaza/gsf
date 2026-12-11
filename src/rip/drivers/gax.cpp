// SPDX-License-Identifier: MIT

// Shin'en's GAX Sound Engine: the builds 2.01D, 2.11 of Jan 4 2002 and those from 3.01 on. agblib finds the copy of the
// library that the cartridge's code calls, its routines, and the songs by their headers. It gives the game's set-up and
// the start of a song as steps of the game's code (gax::StartSteps()): new() on a parameters block, the game's values
// in the block with the song's header, then init(). No table lists the songs: the stub stores each song's header from a
// table.
//
// agblib's profile of each game gives what the game passes to the library for each song: the rates, the set of sound
// effects and its channels, the music's volume and the level of the music's channels, which StartSteps() sets through
// the library's routine after init. A profile here gives what else the rip requires. It comes from the game's code,
// read and run in mGBA 0.11 from reset:
//
// - the images that the start-up code copies to IWRAM and EWRAM in ARM code, and WAITCNT as the game sets it before
//   its first song. The library calls routines in IWRAM, such as the division in Crash Bandicoot Purple and Crash
//   Nitro Kart;
// - the RAM that the game gives the library, and its size, or the library's routine that works the size out;
// - whether the game's interrupt handler calls play, or its main loop.
//
// The game calls the library's interrupt routine at each vertical blank, then play. The stub does the same. A game that
// raises the music's volume after init does it before play (agblib's profile and agblib::gax::RisingVolumes()): the
// stub's main loop stores the volume of each pass, then calls play.
//
// The model's runs make the same calls. The sound DMA reads the library's buffer in RAM, never the cartridge. The
// library keeps the library's code and the whole of each wave that a run read part of.

#include "rip/drivers/gax.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "agblib/agb/game_steps.h"
#include "agblib/agb/gba.h"
#include "agblib/agb/rom.h"
#include "agblib/gax/driver.h"
#include "agblib/gax/game_driver.h"
#include "agblib/gax/player.h"
#include "agblib/gax/song.h"
#include "agblib/sequence_export/agb/settings.h"
#include "agblib/sequence_export/gax/convert.h"

#include "rip/driver.h"
#include "rip/game_steps.h"

namespace gsf::rip
{
namespace
{

namespace gax = agblib::gax;

using agblib::agb::GameStep;

// The instruments of a song's table at most: a pattern names an instrument by a byte.
constexpr uint32_t kMaxInstruments = 256;

// The bytes of the library's code past the highest routine that the stub calls, or its mixer, that a run's reads can
// reach.
constexpr uint32_t kCodeTail = 0x1000;

// The games. Each start-up code's copies are DMA 3 transfers of an image in the cartridge to IWRAM, and in some games
// of the image that follows it to the start of EWRAM. WAITCNT is 0x4014 in every game before its first song: the
// game's code sets it, and the save library's later stores add only the wait of the cartridge's third region
// (0x4314), which the music doesn't read (mGBA 0.11.0, the stores to 0x04000204 in the first 3000 frames).
//
// Crash Bandicoot 2: N-Tranced (AC8E): 3.01. The Thumb start-up code sets WAITCNT at 0x08000250. The sound module's
// start (0x08001880) gives the library 0x2000 bytes at 0x030030B0. Play runs in the main loop (0x08001874), the
// interrupt routine in the game's handler.
//
// Jazz Jackrabbit (AJJE): 3.01, the cartridge's copy of two (the other is in the program for a linked GBA). The
// start-up code copies nothing in ARM code. The menu's set-up calls 0x083126F0, which sets WAITCNT, before new()
// (0x08312C10). The menu, the cutscenes (0x08306680) and the levels (0x08311EDE) give the library 0x1000 bytes at
// 0x0300471C. The game's interrupt handler in IWRAM calls the interrupt routine, then play.
//
// Crash Bandicoot Purple: Ripto's Rampage (BD4E): 3.03A of Jun 30 2003. Its two copies of 3.03A-NJ are in the programs
// for a linked GBA. The ARM start-up code sets WAITCNT at 0x080000F8. The start of a song (0x0803407C) gives the
// library RAM at 0x03000E78, and lets 0x080423D0 set the size. Each frame after init, the sound update (0x08033FF8)
// raises the music's volume by 0x10 up to 0x100, then calls play.
//
// Crash Nitro Kart (BCNE): 3.05. The ARM start-up code sets WAITCNT at 0x080000F4. The start of a song (0x08021AD0)
// gives the library RAM at 0x03002230, and lets 0x0802C538 set the size. Each frame after init, the sound update
// (0x08021A06) raises the music's volume as BD4E's does, then calls play (0x08021A7A).
//
// Rayman Raving Rabbids (BQ3E): 3.05. The start-up code copies nothing in ARM code. The game sets WAITCNT at
// 0x0802ABCA in frame 144, after the save library's stores. It gives the library 0xBB8 bytes at 0x030043B0. Its
// interrupt handler calls the interrupt routine, then play (0x080091C2).
//
// Crash Bandicoot: The Huge Adventure (ACQE): 2.01D. The ARM start-up code copies 0x9C8 bytes to IWRAM with DMA 3
// (0x08000110) and sets WAITCNT at 0x0800017A. It only fills EWRAM. The start of a song (0x080017BC) gives the library
// 0x2000 bytes at 0x030016D0. The game's handler calls the interrupt routine at the vertical blank (0x0800072A), and
// its sound update calls play in the interrupt of line 53 (0x080017B0): the stub's main loop calls play.
//
// Ice Age (AIAE): 2.11 of Jan 4 2002. The Thumb start-up code fills IWRAM, then copies 0x800 bytes to 0x03000010 with
// DMA 3 (0x08000266), and sets WAITCNT at 0x0800025E. The boot's set-up (0x08000310) gives the library 0x2000 bytes at
// 0x030009E0. The game's handler of line 100 (0x08003FE4) calls the interrupt routine, then play, then stores the next
// step of the music's volume. The stub's main loop stores the same step before play: play reads the same volume.
const std::vector<GaxProfile>& Profiles()
{
    static const std::vector<GaxProfile> kProfiles = {
        {
            .code = "AC8E",
            .init = 0x080450A0,
            .copies = {{0x087F8D0C, 0x03000000, 0x2FF8}, {0x087FBD04, 0x02000000, 0x5CC}},
            .waitcnt = 0x4014,
            .workspace = 0x030030B0,
            .workspace_size = 0x2000,
        },
        {
            .code = "AJJE",
            .init = 0x08317CD8,
            .waitcnt = 0x4014,
            .workspace = 0x0300471C,
            .workspace_size = 0x1000,
            .play_in_handler = true,
        },
        {
            .code = "BD4E",
            .init = 0x08042AD4,
            .copies = {{0x08F51840, 0x03000000, 0xE54}, {0x08F52694, 0x02000000, 0x6C1C}},
            .waitcnt = 0x4014,
            .workspace = 0x03000E78,
            .estimate = 0x080423D0,
        },
        {
            .code = "BCNE",
            .init = 0x0802CC3C,
            .copies = {{0x087E3008, 0x03000000, 0x3168}, {0x087E6170, 0x02000000, 0x3C}},
            .waitcnt = 0x4014,
            .workspace = 0x03002230,
            .estimate = 0x0802C538,
        },
        {
            .code = "BQ3E",
            .init = 0x0804E2C0,
            .waitcnt = 0x4014,
            .workspace = 0x030043B0,
            .workspace_size = 0xBB8,
            .play_in_handler = true,
        },
        {
            .code = "ACQE",
            .init = 0x08038080,
            .copies = {{0x087E37BC, 0x03000000, 0x9C8}},
            .waitcnt = 0x4014,
            .workspace = 0x030016D0,
            .workspace_size = 0x2000,
        },
        {
            .code = "AIAE",
            .init = 0x08010F58,
            .copies = {{0x080000FC, 0x03000010, 0x800}},
            .waitcnt = 0x4014,
            .workspace = 0x030009E0,
            .workspace_size = 0x2000,
        },
    };
    return kProfiles;
}

// Sets the value of the store at `address` in `steps`. Throws std::logic_error where `steps` has no store there.
void SetStoredValue(std::vector<GameStep>& steps, uint32_t address, uint32_t value)
{
    for (GameStep& step : steps)
    {
        if (step.size != 0 && step.address == address)
        {
            step.values.at(0) = value;
            return;
        }
    }

    throw std::logic_error("the set-up of the library has no store at " + agblib::agb::Hex(address));
}

// The songs of the library's copy in a game with a profile, by the order of their headers. Every song is music.
class GaxDriver : public SongListDriver<gax::DriverInfo>
{
public:
    GaxDriver(const agblib::agb::Rom& rom, gax::DriverInfo info, const GaxProfile& profile)
        : SongListDriver(std::move(info)), rom_(rom), profile_(profile), waves_(WaveSpans())
    {
        LogWarnings();
        for (const gax::Song& song : info_.songs)
        {
            tags_.titles.push_back(song.title);
            tags_.artists.push_back(song.author);
        }
    }

    std::string Name() const override
    {
        return "Shin'en's GAX Sound Engine";
    }

    StubPlan Plan() const override
    {
        return GaxPlan(info_, profile_);
    }

    void CompleteReads(std::vector<uint8_t>& reads) const override
    {
        const gax::Routines routines = info_.GameRoutines();
        const uint32_t mixer = info_.copies[size_t(info_.game_copy)].mixer;
        MarkCodeSpan(reads, {routines.new_params, routines.init, routines.interrupt, routines.play, mixer}, kCodeTail);
        KeepWholeSpans(reads, waves_);
    }

    const GameTags* Tags() const override
    {
        return &tags_;
    }

    std::optional<xsflib::rip::Timing> SongTiming(int song) const override
    {
        // The model plays the song with agblib's profile of the game, the rise of the music volume included.
        const agblib::sequence_export::agb::ConvertSettings settings;
        return TimingOfReport(agblib::sequence_export::gax::InspectSong(rom_, info_, song, settings));
    }

private:
    // Each wave that a song's instruments play.
    std::vector<RomSpan> WaveSpans() const
    {
        std::set<std::pair<uint32_t, uint32_t>> waves;
        for (const gax::Song& song : info_.songs)
        {
            gax::Instrument instrument;
            for (uint32_t number = 0; number < kMaxInstruments &&
                                      gax::ReadInstrument(rom_, song.instruments, number, instrument, info_.layout);
                 number++)
            {
                for (const uint8_t wave_number : instrument.waves)
                {
                    const gax::Wave wave = gax::ReadWave(rom_, song.waves, wave_number);
                    if (!instrument.empty && wave.points != 0 && wave.size != 0)
                    {
                        waves.insert({wave.points, wave.size});
                    }
                }
            }
        }

        return SpansOf(waves);
    }

    const agblib::agb::Rom& rom_;
    const GaxProfile& profile_;
    std::vector<RomSpan> waves_;
    GameTags tags_;
};

} // namespace

const GaxProfile* FindGaxProfile(std::string_view code, uint8_t version, uint32_t init)
{
    return FindProfile(std::span<const GaxProfile>(Profiles()), code, version, &GaxProfile::init, init);
}

std::vector<GameStep> GaxSongSteps(const gax::DriverInfo& info, const GaxProfile& profile, const gax::Song& song)
{
    std::vector<GameStep> steps = gax::StartSteps(info, song.entry, info.SettingsOf(song.address));
    SetStoredValue(steps, gax::kGameParams + gax::kParamsWorkspace, profile.workspace);
    if (profile.workspace_size != 0)
    {
        SetStoredValue(steps, gax::kGameParams + gax::kParamsWorkspaceSize, profile.workspace_size);
    }

    // The size's call goes in just before init.
    if (profile.estimate != 0)
    {
        const uint32_t init = info.GameRoutines().init | 1;
        const auto is_init = [init](const GameStep& step)
        {
            return step.size == 0 && step.address == init;
        };
        steps.insert(std::find_if(steps.begin(), steps.end(), is_init),
                     {.address = profile.estimate | 1, .values = {gax::kGameParams}});
    }

    return steps;
}

StubPlan GaxPlan(const gax::DriverInfo& info, const GaxProfile& profile)
{
    StubPlan plan;
    if (profile.waitcnt != 0)
    {
        plan.start.push_back(Operation::Store(agblib::agb::kRegWaitCnt, {profile.waitcnt}, 2));
    }

    for (const StartUpCopy& copy : profile.copies)
    {
        plan.start.push_back(Operation::Copy(copy.source, copy.destination, copy.size));
    }

    std::vector<std::vector<GameStep>> starts;
    for (const gax::Song& song : info.songs)
    {
        starts.push_back(GaxSongSteps(info, profile, song));
    }

    for (Operation& operation : SongStartOperations(starts))
    {
        plan.start.push_back(std::move(operation));
    }

    // The interrupt routine at each vertical blank, then play.
    const gax::Routines routines = info.GameRoutines();
    const Operation play = Operation::Call(routines.play | 1);
    std::vector<Operation> handler = {Operation::Call(routines.interrupt | 1)};
    if (profile.play_in_handler)
    {
        handler.push_back(play);
    }
    else
    {
        plan.frame = {play};
    }

    plan.handlers = {{kIrqVblank, std::move(handler), 1.0}};

    // The rise of the game's settings. The fade stores one rise for every song, in the main loop before play. A game
    // with scenes could rise otherwise for some songs, and a game whose handler calls play would play before the
    // fade's store: neither rips right, so the rip stops.
    const auto rises = [](const gax::SceneSettings& scene)
    {
        return scene.settings.volume_rise != 0;
    };
    const bool scene_rises = std::any_of(info.scenes.begin(), info.scenes.end(), rises);
    const std::vector<uint32_t> rise = gax::RisingVolumes(info.settings);
    if ((!rise.empty() || scene_rises) && !info.scenes.empty())
    {
        throw std::logic_error("the rip has no rise of the music's volume for a game with scenes");
    }

    if (!rise.empty() && profile.play_in_handler)
    {
        throw std::logic_error("the rip has no rise of the music's volume for a game whose handler calls play");
    }

    if (!rise.empty())
    {
        plan.fade = {Operation::Store(gax::kGameParams + info.build->params_volume, PassTable(rise), 2)};
    }

    return plan;
}

std::unique_ptr<Driver> FindGax(const agblib::agb::Rom& rom, std::string& error)
{
    gax::DriverInfo info;
    if (!gax::DetectDriver(rom, info, error))
    {
        return nullptr;
    }

    const std::string code = rom.GameCode();
    const uint8_t version = rom.Version();
    const uint32_t init = info.GameRoutines().init;
    const GaxProfile* profile = FindGaxProfile(code, version, init);
    if (!profile || info.build == nullptr)
    {
        error = NoProfileError("Shin'en's GAX Sound Engine", GameWithRoutine(code, version, "init", init));
        return nullptr;
    }

    return std::make_unique<GaxDriver>(rom, std::move(info), *profile);
}

} // namespace gsf::rip
