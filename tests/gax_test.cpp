// SPDX-License-Identifier: MIT

// Tests of Shin'en's GAX Sound Engine in gsf: a game without a profile, on agblib's synthetic cartridge, and the steps
// and the plan of three profiles, on a detection's result made by hand. The profiles' routines and values come from the
// games' code (src/rip/drivers/gax.cpp).

#include "rip/drivers/gax.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "agblib/agb/game_steps.h"
#include "agblib/agb/gba.h"
#include "agblib/gax/driver.h"
#include "agblib/gax/game_driver.h"
#include "agblib/testing/gax_cart.h"
#include "xsflib/testing/check.h"

#include "rip/driver.h"
#include "rip/stub.h"

namespace
{

namespace gax = agblib::gax;

using agblib::agb::GameStep;
using gsf::rip::Operation;

// The routines of the copy that a detection's result gives the game, as the finder reads them in each game.
struct GameCopy
{
    const char* version;
    const char* date;
    gax::Routines routines;
};

// A detection's result for the game's copy in the game `code`, with songs at `headers` and agblib's profile of the
// game. Each song's entry is its header, as in the builds from 3.0 on, or the address in `entries` at its place.
gax::DriverInfo MakeInfo(const char* code, const GameCopy& copy, const std::vector<uint32_t>& headers,
                         const std::vector<uint32_t>& entries = {})
{
    gax::Version version;
    version.text = copy.version;
    version.date = copy.date;
    gax::DriverInfo info;
    info.version = version;
    info.build = gax::FindBuild(version);
    info.copies.push_back({.routines = copy.routines});
    info.game_copy = 0;
    XSFLIB_CHECK(gax::SetGameSettings(code, info));
    for (size_t i = 0; i < headers.size(); i++)
    {
        info.songs.push_back({.address = headers[i], .entry = i < entries.size() ? entries[i] : headers[i]});
    }

    return info;
}

// Crash Nitro Kart's copy.
const GameCopy kBcne = {"3.05",
                        "Aug 13 2003",
                        {.new_params = 0x0802C75C,
                         .init = 0x0802CC3C,
                         .interrupt = 0x0802D660,
                         .play = 0x0802D780,
                         .channel_volume = 0x0802DC08}};

// Jazz Jackrabbit's copy.
const GameCopy kAjje = {"3.01",
                        "Sep 13 2002",
                        {.new_params = 0x083177CC,
                         .init = 0x08317CD8,
                         .interrupt = 0x083186FC,
                         .play = 0x0831881C,
                         .channel_volume = 0x08318CA4}};

// Ice Age's copy, of the build 2.11 of Jan 4 2002.
const GameCopy kAiae = {"2.11",
                        "Jan  4 2002",
                        {.new_params = 0x08010B78,
                         .init = 0x08010F58,
                         .interrupt = 0x08011624,
                         .play = 0x0801178C,
                         .channel_volume = 0x08011EA0}};

// The value of the store at the parameters block's `offset` in `steps`, or nothing.
std::optional<uint32_t> Stored(const std::vector<GameStep>& steps, uint32_t offset)
{
    for (const GameStep& step : steps)
    {
        if (step.size != 0 && step.address == gax::kGameParams + offset)
        {
            return step.values.at(0);
        }
    }

    return std::nullopt;
}

// The place of the call of `routine` (Thumb) in `steps`, or -1.
int CallPlace(const std::vector<GameStep>& steps, uint32_t routine)
{
    for (size_t i = 0; i < steps.size(); i++)
    {
        if (steps[i].size == 0 && steps[i].address == (routine | 1))
        {
            return int(i);
        }
    }

    return -1;
}

void TestNoProfile()
{
    // A game code of a profile on a cartridge without the library's routines: the library, but no profile.
    agblib::testing::gax_cart::Cart cart;
    agblib::testing::gax_cart::TestSong song;
    song.tables = {{{0, 0}}};
    song.patterns = {{0, {1}}};
    cart.PutSong(0, song);
    cart.Image().SetGameCode("BCNE");
    std::string error;

    const std::unique_ptr<gsf::rip::Driver> driver = gsf::rip::FindDriver(cart.ToRom(), error);

    XSFLIB_CHECK(driver == nullptr);
    XSFLIB_CHECK(error.find("GAX Sound Engine") != std::string::npos);
    XSFLIB_CHECK(error.find("BCNE") != std::string::npos && error.find("is in no profile") != std::string::npos);
}

void TestSongSteps()
{
    // Crash Nitro Kart: the game's RAM for the library, agblib's profile with the music's volume at 0, the size's
    // routine just before init, and agblib's call of the channels' level after it.
    const gsf::rip::GaxProfile* profile = gsf::rip::FindGaxProfile("BCNE", 0, kBcne.routines.init);
    XSFLIB_REQUIRE(profile != nullptr);
    const gax::DriverInfo info = MakeInfo("BCNE", kBcne, {0x0845590C});

    const std::vector<GameStep> steps = gsf::rip::GaxSongSteps(info, *profile, info.songs[0]);

    XSFLIB_REQUIRE(steps.size() >= 4);
    XSFLIB_CHECK(CallPlace(steps, kBcne.routines.new_params) == 0);
    XSFLIB_CHECK(Stored(steps, gax::kParamsWorkspace) == 0x03002230u);
    XSFLIB_CHECK(Stored(steps, gax::kParamsVolume) == 0u && Stored(steps, gax::kParamsRate) == 11000u);
    XSFLIB_CHECK(Stored(steps, gax::kParamsFxRate) == 8000u && Stored(steps, gax::kParamsFxChannels) == 3u);
    XSFLIB_CHECK(Stored(steps, info.build->params_song) == 0x0845590Cu);
    const int init = CallPlace(steps, kBcne.routines.init);
    XSFLIB_CHECK(init == int(steps.size()) - 2 && CallPlace(steps, 0x0802C538) == init - 1);
    XSFLIB_CHECK(steps.back().address == (0x0802DC08 | 1) &&
                 steps.back().values == (std::vector<uint32_t>{0xFFFFFFFF, 0x100}));
}

void TestRisingVolumePlan()
{
    // Crash Nitro Kart's plan: WAITCNT and the start-up code's two copies, the interrupt routine at the vertical
    // blank, then in the main loop the volume of each pass and play.
    const gsf::rip::GaxProfile* profile = gsf::rip::FindGaxProfile("BCNE", 0, kBcne.routines.init);
    XSFLIB_REQUIRE(profile != nullptr);
    const gax::DriverInfo info = MakeInfo("BCNE", kBcne, {0x0845590C, 0x08458724});

    const gsf::rip::StubPlan plan = gsf::rip::GaxPlan(info, *profile);

    XSFLIB_REQUIRE(plan.start.size() > 3 && plan.handlers.size() == 1 && plan.frame.size() == 1);
    XSFLIB_CHECK(plan.start[0].kind == Operation::Kind::kStore && plan.start[0].address == agblib::agb::kRegWaitCnt);
    XSFLIB_CHECK(plan.start[1].kind == Operation::Kind::kCopy && plan.start[1].destination == 0x03000000);
    XSFLIB_CHECK(plan.start[2].kind == Operation::Kind::kCopy && plan.start[2].destination == 0x02000000);
    XSFLIB_CHECK(plan.handlers[0].interrupt == gsf::rip::kIrqVblank && plan.handlers[0].operations.size() == 1 &&
                 plan.handlers[0].operations[0].address == (kBcne.routines.interrupt | 1));
    XSFLIB_CHECK(plan.frame[0].address == (kBcne.routines.play | 1));
    XSFLIB_REQUIRE(plan.fade.size() == 1 && plan.fade[0].values.size() == 1);
    const std::vector<uint32_t>& volumes = plan.fade[0].values[0].by_pass;
    XSFLIB_CHECK(plan.fade[0].address == gax::kGameParams + gax::kParamsVolume && plan.fade[0].size == 2);
    XSFLIB_CHECK(volumes.size() == 16 && volumes.front() == 0x10 && volumes.back() == 0x100);
}

void TestEarlierBuildPlan()
{
    // Ice Age's plan: the start-up code's copy to 0x03000010, the rate 15769, and the rise after play, which the main
    // loop stores before play at the volume's place in the parameters of the builds before 3.0. The first play after
    // init runs at 0, and no call of channel_volume follows init. Init takes the song's list of handlers, "interface"'s
    // at 0x080CF8F8, not its header.
    const gsf::rip::GaxProfile* profile = gsf::rip::FindGaxProfile("AIAE", 0, kAiae.routines.init);
    XSFLIB_REQUIRE(profile != nullptr);
    const gax::DriverInfo info = MakeInfo("AIAE", kAiae, {0x080CF7A4, 0x080CC5A0}, {0x080CF8F8, 0x080CC6D4});
    XSFLIB_REQUIRE(info.build != nullptr);

    const gsf::rip::StubPlan plan = gsf::rip::GaxPlan(info, *profile);
    const std::vector<GameStep> steps = gsf::rip::GaxSongSteps(info, *profile, info.songs[0]);

    XSFLIB_REQUIRE(plan.start.size() > 2 && plan.frame.size() == 1 && plan.fade.size() == 1);
    XSFLIB_CHECK(plan.start[0].address == agblib::agb::kRegWaitCnt && plan.start[0].values.at(0).constant == 0x4014);
    XSFLIB_CHECK(plan.start[1].kind == Operation::Kind::kCopy && plan.start[1].address == 0x080000FC &&
                 plan.start[1].destination == 0x03000010 && plan.start[1].size == 0x800);
    XSFLIB_CHECK(plan.frame[0].address == (kAiae.routines.play | 1));
    XSFLIB_CHECK(plan.fade[0].address == gax::kGameParams + 0x10 && plan.fade[0].size == 2);
    const std::vector<uint32_t>& volumes = plan.fade[0].values.at(0).by_pass;
    XSFLIB_CHECK(volumes.size() == 33 && volumes[0] == 0 && volumes[1] == 8 && volumes.back() == 0x100);
    XSFLIB_CHECK(Stored(steps, gax::kParamsWorkspace) == 0x030009E0u && Stored(steps, 0x10) == 0u);
    XSFLIB_CHECK(Stored(steps, gax::kParamsRate) == 15769u && Stored(steps, 0x0E) == 4u &&
                 Stored(steps, 0x2C) == 0x0813EC3Cu);
    XSFLIB_CHECK(Stored(steps, info.build->params_song) == 0x080CF8F8u);
    XSFLIB_CHECK(CallPlace(steps, kAiae.routines.init) == int(steps.size()) - 1);
}

void TestSongRatesPlan()
{
    // Jazz Jackrabbit: WAITCNT as the menu's set-up sets it. The credits take the rate of the menu and the song's
    // channels for effects, mainmusic those of a level. Play runs in the handler, after the interrupt routine, and
    // nothing rises.
    const gsf::rip::GaxProfile* profile = gsf::rip::FindGaxProfile("AJJE", 0, kAjje.routines.init);
    XSFLIB_REQUIRE(profile != nullptr);
    const gax::DriverInfo info = MakeInfo("AJJE", kAjje, {0x0835EDE0, 0x0835F9FC});

    const gsf::rip::StubPlan plan = gsf::rip::GaxPlan(info, *profile);

    std::vector<uint32_t> rates;
    std::vector<uint32_t> fx_channels;
    for (const Operation& operation : plan.start)
    {
        if (operation.kind == Operation::Kind::kStore && operation.address == gax::kGameParams + gax::kParamsRate)
        {
            rates = operation.values.at(0).table;
        }

        if (operation.kind == Operation::Kind::kStore && operation.address == gax::kGameParams + gax::kParamsFxChannels)
        {
            fx_channels = operation.values.at(0).table;
        }
    }

    XSFLIB_REQUIRE(!plan.start.empty());
    XSFLIB_CHECK(plan.start[0].address == agblib::agb::kRegWaitCnt && plan.start[0].values.at(0).constant == 0x4014);
    XSFLIB_CHECK(rates == (std::vector<uint32_t>{21025, 18158}));
    XSFLIB_CHECK(fx_channels == (std::vector<uint32_t>{gax::kFxChannelsOfHeader, 4}));
    XSFLIB_REQUIRE(plan.handlers.size() == 1 && plan.handlers[0].operations.size() == 2);
    XSFLIB_CHECK(plan.handlers[0].operations[1].address == (kAjje.routines.play | 1));
    XSFLIB_CHECK(plan.frame.empty() && plan.fade.empty());
}

void TestRiseThatDoesntRip()
{
    // A rise of the music's volume rips only in the main loop of a game without scenes. Jazz Jackrabbit has scenes and
    // calls play in its handler: with a rise, its plan stops at the scenes, and without its scenes at the handler.
    const gsf::rip::GaxProfile* profile = gsf::rip::FindGaxProfile("AJJE", 0, kAjje.routines.init);
    XSFLIB_REQUIRE(profile != nullptr);
    gax::DriverInfo rising = MakeInfo("AJJE", kAjje, {0x0835EDE0, 0x0835F9FC});
    rising.settings.volume_rise = 0x10;
    gax::DriverInfo scene_rising = MakeInfo("AJJE", kAjje, {0x0835EDE0, 0x0835F9FC});
    scene_rising.scenes[0].settings.volume_rise = 0x10;
    gax::DriverInfo without_scenes = rising;
    without_scenes.scenes.clear();

    const std::string scenes = xsflib::testing::ErrorOf([&] { gsf::rip::GaxPlan(rising, *profile); });
    const std::string scene = xsflib::testing::ErrorOf([&] { gsf::rip::GaxPlan(scene_rising, *profile); });
    const std::string handler = xsflib::testing::ErrorOf([&] { gsf::rip::GaxPlan(without_scenes, *profile); });

    XSFLIB_CHECK(scenes.find("scenes") != std::string::npos && scene == scenes);
    XSFLIB_CHECK(handler.find("handler calls play") != std::string::npos);
}

} // namespace

int main()
{
    TestNoProfile();
    TestSongSteps();
    TestRisingVolumePlan();
    TestEarlierBuildPlan();
    TestSongRatesPlan();
    TestRiseThatDoesntRip();

    return xsflib::testing::Summary("gax");
}
