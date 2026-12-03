// SPDX-License-Identifier: MIT

// Tests of the sets of the Classic NES Series, on agblib's synthetic cartridge and its synthetic disk: the detection,
// the songs, the stub, the bytes that the library keeps and the timings. The synthetic cartridge has no emulator, so
// the stub runs up to the last exit of the loader.

#include "rip/drivers/classic_nes.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "agblib/agb/gba.h"
#include "agblib/agb/rom.h"
#include "agblib/agb/system.h"
#include "agblib/classic_nes/player_patch.h"
#include "agblib/classic_nes/program.h"
#include "agblib/testing/agb_cart.h"
#include "agblib/testing/classic_nes_cart.h"
#include "agblib/testing/classic_nes_disk.h"
#include "ntdlib/arm/cpu.h"
#include "xsflib/bytes.h"
#include "xsflib/rip/length.h"
#include "xsflib/testing/check.h"

#include "rip/cartridge.h"
#include "rip/driver.h"
#include "rip/rip.h"
#include "rip/stub.h"

namespace
{

namespace cart = agblib::testing::classic_nes_cart;
namespace disk = agblib::testing::classic_nes_disk;
namespace nes = agblib::classic_nes;

using agblib::agb::kRomBase;

// The synthetic game, with a request of two bits after the music's eight, for which the driver plays the looping song,
// and a song after the effect. The synthetic driver doesn't read that song's variable.
constexpr uint16_t kLastVariable = 0x0602;

std::vector<nes::Game> TestGames()
{
    nes::Game game = cart::GameOf(cart::Program());
    game.requests.push_back({.address = kLastVariable, .bits = 0x01});
    game.requests[0].values = {cart::kLoopingSong | cart::kEndingSong};

    return {game};
}

// The number of the request of `value` in the variable `address`, in the state `state` of the game.
int NumberOf(const nes::Game& game, uint16_t address, uint8_t value, uint8_t state = 0)
{
    const std::vector<nes::Request> requests = nes::RequestsOf(game.requests);
    const auto is_request = [&](const nes::Request& r)
    {
        return r.address == address && r.value == value && r.state == state;
    };
    const auto found = std::find_if(requests.begin(), requests.end(), is_request);

    return int(found - requests.begin());
}

// The synthetic game as one with states and two drivers: a request in a state, and one that another routine takes. The
// stub writes both into the player, and the NES program never runs.
std::vector<nes::Game> GamesWithStates()
{
    nes::Game game = cart::GameOf(cart::Program());
    game.state_variable = 0x0007;
    game.requests = {{.address = cart::kMusic, .bits = 0x03, .state = 0x05},
                     {.address = cart::kEffects, .bits = 0x80, .song_bits = 0, .driver = 0x9000}};

    return {game};
}

// The synthetic game of the Disk System, with three states and two drivers.
std::vector<nes::Game> DiskGames()
{
    return {disk::DiskGameOf(disk::DiskProgram())};
}

agblib::agb::Rom DiskRom()
{
    return disk::DiskCart(disk::DiskProgram()).ToRom();
}

// The driver of `rom`, which has to outlive it, with the game that `games` describes.
std::unique_ptr<gsf::rip::Driver> DriverOf(const agblib::agb::Rom& rom,
                                           const std::vector<nes::Game>& games = TestGames())
{
    std::string error;
    std::unique_ptr<gsf::rip::Driver> driver = gsf::rip::FindClassicNesOf(rom, games, error);
    XSFLIB_CHECK(driver && error.empty());

    return driver;
}

void TestDetection()
{
    const agblib::agb::Rom rom = cart::Cart(cart::Program()).ToRom();

    const std::unique_ptr<gsf::rip::Driver> driver = DriverOf(rom);

    // The music's nine requests, the one effect, and the song after it.
    XSFLIB_REQUIRE(driver != nullptr);
    XSFLIB_CHECK(driver->Name() == "the Classic NES Series emulator" && driver->Log().size() == 2);
    XSFLIB_CHECK(driver->SongCount() == 11);
    XSFLIB_CHECK(driver->HasSong(0) && driver->HasSong(8) && !driver->HasSong(9) && driver->HasSong(10));
    XSFLIB_CHECK(!driver->HasSong(-1) && !driver->HasSong(11));
    XSFLIB_CHECK(!driver->HasEffect(8) && driver->HasEffect(9) && !driver->HasEffect(10));
    XSFLIB_CHECK(!driver->HasEffect(-1) && !driver->HasEffect(11));
    XSFLIB_CHECK(driver->Log()[1] == "10 songs, 1 sound effects");
}

void TestDetectionErrors()
{
    const std::vector<nes::Game> games = TestGames();
    const auto error_of = [&](const std::vector<uint8_t>& program)
    {
        const agblib::agb::Rom rom = cart::Cart(program).ToRom();
        std::string error;
        XSFLIB_CHECK(!gsf::rip::FindClassicNesOf(rom, games, error));

        return error;
    };

    // Another NES program than the one whose addresses the game's facts give.
    std::vector<uint8_t> program = cart::Program();
    program[0] ^= 1;
    XSFLIB_CHECK(error_of(program).starts_with(
        "the Classic NES Series emulator: the NES program of TNES is another one (SHA-1 "));

    // A game without facts, and a cartridge with other entry code.
    const agblib::agb::Rom rom = cart::Cart(cart::Program()).ToRom();
    std::string error;
    XSFLIB_CHECK(!gsf::rip::FindClassicNes(rom, error));
    XSFLIB_CHECK(error.starts_with("the Classic NES Series emulator: the game TNES (version 0) is in no profile"));

    const agblib::agb::Rom other = agblib::testing::agb_files::CartImage(0x1000).ToRom();
    XSFLIB_CHECK(!gsf::rip::FindClassicNesOf(other, games, error) && error.empty());

    // A bank of clips that isn't in the cartridge.
    const agblib::agb::Rom disk_rom = DiskRom();
    std::vector<nes::Game> disk_games = DiskGames();
    disk_games[0].disk->clips.end = uint32_t(disk_rom.Size()) + 1;
    XSFLIB_CHECK(!gsf::rip::FindClassicNesOf(disk_rom, disk_games, error));
    XSFLIB_CHECK(error == "the Classic NES Series emulator: the bank of clips of TNES isn't in the cartridge");
}

// The work memory once the set's stub has started `song` and the loader has left for `last_target`.
std::vector<uint8_t> RunStub(const agblib::agb::Rom& rom, const gsf::rip::Driver& driver, int song,
                             uint32_t last_target)
{
    std::string error;
    const std::optional<gsf::rip::SetImage> set =
        gsf::rip::PlaceStub(gsf::rip::CartridgeImage(rom), driver, driver.Plan(), uint32_t(song), error);
    XSFLIB_CHECK(set.has_value());
    if (!set)
    {
        return {};
    }

    agblib::agb::Rom image;
    image.Assign(set->image);
    agblib::agb::System gba(image);
    gba.MapVram();
    gba.Cpu().Jump(kRomBase, ntdlib::arm::Mode::kSystem);
    gba.Cpu().SetStopAddress(last_target);
    XSFLIB_CHECK(gba.Cpu().Run(10'000'000) == ntdlib::arm::StopReason::kStopAddress);
    XSFLIB_CHECK(gba.Cpu().Reg(13) == cart::kSystemStack);

    static_assert(disk::kProgramSize == cart::kProgramSize);
    std::vector<uint8_t> memory(cart::kProgramSize);
    for (size_t i = 0; i < memory.size(); i++)
    {
        memory[i] = uint8_t(gba.Load(agblib::agb::kEwramBase + uint32_t(i), 1));
    }

    return memory;
}

// The stub of each song of `rom`, with the game that `games` describes, leaves the NES program `program` in the work
// memory with the player's patch of the song's request, once the loader has left for `last_target`.
void CheckStubs(const agblib::agb::Rom& rom, uint32_t last_target, const std::vector<nes::Game>& games = TestGames(),
                const std::vector<uint8_t>& program = cart::Program())
{
    const nes::Game& game = games[0];
    const std::vector<nes::Request> requests = nes::RequestsOf(game.requests);
    const std::unique_ptr<gsf::rip::Driver> driver = DriverOf(rom, games);
    XSFLIB_REQUIRE(driver != nullptr && driver->SongCount() == int(requests.size()));

    for (int song = 0; song < driver->SongCount(); song++)
    {
        std::vector<uint8_t> expected = program;
        nes::ApplyPlayerPatch(game, requests[size_t(song)], expected);

        XSFLIB_CHECK(RunStub(rom, *driver, song, last_target) == expected);
    }
}

void TestStub()
{
    CheckStubs(cart::Cart(cart::Program()).ToRom(), cart::kLastTarget);
}

// The first generation's loader leaves once, for the emulator's first code.
void TestFirstGenerationStub()
{
    CheckStubs(cart::FirstCart(cart::Program()).ToRom(), cart::kFirstTarget);
}

// The player has the state of the request and the routine of the driver that takes it.
void TestStubOfStates()
{
    CheckStubs(cart::Cart(cart::Program()).ToRom(), cart::kLastTarget, GamesWithStates());
}

// The player is in the copy of the disk: in the program's file, and the disk's ID that the file has. The hook writes it
// before the emulator loads the file.
void TestStubOfDisk()
{
    CheckStubs(DiskRom(), cart::kLastTarget, DiskGames(), disk::DiskProgram());
}

// The stub of `rom`, with the game that `games` describes, ends with the words `table`, and has the same size at every
// address.
void CheckSongTable(const agblib::agb::Rom& rom, const std::vector<nes::Game>& games,
                    const std::vector<uint32_t>& table)
{
    const std::unique_ptr<gsf::rip::Driver> driver = DriverOf(rom, games);
    XSFLIB_REQUIRE(driver != nullptr);

    const std::optional<gsf::rip::Stub> stub = driver->ReadyStub(kRomBase + 0x20000);
    const std::optional<gsf::rip::Stub> elsewhere = driver->ReadyStub(kRomBase + 0x1F00000);

    XSFLIB_REQUIRE(stub && elsewhere);
    XSFLIB_CHECK(stub->loop == 0 && stub->power_on == 0 && stub->code.size() == elsewhere->code.size());
    const size_t start = stub->code.size() - 4 * table.size();
    for (size_t i = 0; i < table.size(); i++)
    {
        XSFLIB_CHECK(xsflib::LoadLe32(&stub->code[start + 4 * i]) == table[i]);
    }
}

// The table of the songs' records is at the end of the stub: the bytes of the player that differ, the value and the low
// byte of the variable's address.
void TestSongTable()
{
    CheckSongTable(cart::Cart(cart::Program()).ToRom(), TestGames(),
                   {0x0001, 0x0002, 0x0004, 0x0008, 0x0010, 0x0020, 0x0040, 0x0080, 0x0003, 0x0101, 0x0201});
}

// A song of the disk has the low byte of the list of files, the value, the driver's address and the side: a record of
// five bytes. The table of the first words has the first four.
void TestSongTableOfDisk()
{
    CheckSongTable(DiskRom(), DiskGames(),
                   {0x60800160, 0x60800260, 0x60800460, 0x60800860, 0x60800162, 0x61200165, 0, 0, 0, 0, 1, 0});
}

// The library keeps the spans of the content, and none of the bytes around them.
void TestKeptSpans()
{
    const agblib::agb::Rom rom = cart::Cart(cart::Program()).ToRom();
    const std::ptrdiff_t end = cart::kProgram + cart::kProgramSize - kRomBase;
    const auto reads_of = [&](const std::vector<nes::Game>& games)
    {
        const std::unique_ptr<gsf::rip::Driver> driver = DriverOf(rom, games);
        std::vector<uint8_t> reads(rom.Size());
        driver->CompleteReads(reads);

        return reads;
    };
    const auto expected_of = [&](std::span<const nes::ContentSpan> spans)
    {
        std::vector<uint8_t> reads(rom.Size());
        for (const nes::ContentSpan& span : spans)
        {
            std::fill(reads.begin() + span.start, reads.begin() + span.end, uint8_t{1});
        }

        return reads;
    };

    std::vector<nes::Game> games = TestGames();
    const std::vector<nes::ContentSpan> whole = {{0xC0, uint32_t(end)}};
    XSFLIB_CHECK(reads_of(games) == expected_of(whole));

    const std::vector<nes::ContentSpan> parts = {{0xC0, 0x200}, {0x300, uint32_t(end)}};
    games[0].content = parts;
    XSFLIB_CHECK(reads_of(games) == expected_of(parts));
}

// The library of a disk has the bank of clips too, which the emulator plays from the cartridge.
void TestKeptClips()
{
    const agblib::agb::Rom rom = DiskRom();
    const std::vector<nes::Game> games = DiskGames();
    const std::unique_ptr<gsf::rip::Driver> driver = DriverOf(rom, games);
    XSFLIB_REQUIRE(driver != nullptr);

    std::vector<uint8_t> reads(rom.Size());
    driver->CompleteReads(reads);

    const size_t clips = disk::kClips - kRomBase;
    const size_t size = disk::Clips().size();
    XSFLIB_CHECK(!reads[clips - 1] && !reads[clips + size]);
    XSFLIB_CHECK(std::count(reads.begin() + std::ptrdiff_t(clips), reads.begin() + std::ptrdiff_t(clips + size), 1) ==
                 std::ptrdiff_t(size));
}

void TestTimings()
{
    const nes::Game game = TestGames()[0];
    const agblib::agb::Rom rom = cart::Cart(cart::Program()).ToRom();
    const std::unique_ptr<gsf::rip::Driver> driver = DriverOf(rom);
    XSFLIB_REQUIRE(driver != nullptr);
    const auto timing_of = [&](uint16_t variable, uint8_t value)
    {
        return driver->SongTiming(NumberOf(game, variable, value));
    };

    // 5 ticks, then two passes of 6, at 16.7427 ms a tick: 284.6 ms, and a pass of 100.5 ms.
    const std::optional<xsflib::rip::Timing> looping = timing_of(cart::kMusic, cart::kLoopingSong);
    XSFLIB_REQUIRE(looping && looping->loop);
    XSFLIB_CHECK(looping->length_ms == 285 && looping->fade_ms == 7000 && !looping->silent);
    XSFLIB_CHECK(looping->loop->length_ms == 100 && looping->loop->start_ms == 85);

    // 5 ticks: 83.7 ms.
    const std::optional<xsflib::rip::Timing> ending = timing_of(cart::kMusic, cart::kEndingSong);
    XSFLIB_REQUIRE(ending.has_value());
    XSFLIB_CHECK(ending->length_ms == 84 && ending->fade_ms == 0 && !ending->loop);
    XSFLIB_CHECK(timing_of(cart::kEffects, cart::kNoteEffect)->length_ms == 84);

    const std::optional<xsflib::rip::Timing> silent = timing_of(cart::kMusic, cart::kSilentSong);
    XSFLIB_CHECK(silent && silent->silent);

    // The songs that the NES program can't run, and numbers that aren't songs.
    XSFLIB_CHECK(!timing_of(cart::kMusic, cart::kBadSong) && !timing_of(cart::kMusic, cart::kStuckSong));
    XSFLIB_CHECK(!driver->SongTiming(-1) && !driver->SongTiming(driver->SongCount()));
}

// The run of a song loads the files of its state, and has the cartridge's clips.
void TestTimingsOfDisk()
{
    const std::vector<nes::Game> games = DiskGames();
    const agblib::agb::Rom rom = DiskRom();
    const std::unique_ptr<gsf::rip::Driver> driver = DriverOf(rom, games);
    XSFLIB_REQUIRE(driver != nullptr);
    const auto timing_of = [&](uint8_t value, uint8_t state)
    {
        return driver->SongTiming(NumberOf(games[0], disk::kMusic, value, state));
    };

    // 5 ticks, then a loop of 6 ticks with the first side's file, or of 16 with the second side's.
    const std::optional<xsflib::rip::Timing> first = timing_of(disk::kLoopingSong, 0);
    const std::optional<xsflib::rip::Timing> second = timing_of(disk::kLoopingSong, 1);
    XSFLIB_REQUIRE(first && first->loop && second && second->loop);
    XSFLIB_CHECK(first->length_ms == 285 && first->loop->length_ms == 100);
    XSFLIB_CHECK(second->length_ms == 619 && second->loop->length_ms == 268);

    // The second driver's note of 5 ticks, 20 ticks of a clip that starts again at each, and one clip of 3 ticks.
    XSFLIB_CHECK(timing_of(disk::kNoteSong, 2)->length_ms == 84);
    XSFLIB_CHECK(timing_of(disk::kClipSong, 0)->length_ms == 335);
    XSFLIB_CHECK(timing_of(disk::kOneClip, 0)->length_ms == 50);
}

// The mark of a song's start: the RAM after the first tick, in which the driver has taken the request.
void TestMarkOfStart()
{
    const agblib::agb::Rom rom = cart::Cart(cart::Program()).ToRom();
    const std::unique_ptr<gsf::rip::Driver> driver = DriverOf(rom);
    XSFLIB_REQUIRE(driver != nullptr);

    const std::optional<gsf::rip::StartMark> mark = driver->MarkOfStart(0);

    XSFLIB_REQUIRE(mark && mark->bytes.size() == nes::kNesRamSize);
    XSFLIB_CHECK(mark->address == cart::kRam && mark->frames == 2);
    XSFLIB_CHECK(mark->bytes[cart::kMusic] == 0 && mark->bytes[0x10] == cart::kLoopingSong && mark->bytes[0x11] == 1);
    XSFLIB_CHECK(!driver->MarkOfStart(-1) && !driver->MarkOfStart(driver->SongCount()));
}

// The first tick of a song of a disk comes after the load of its state's files.
void TestMarkOfStartOfDisk()
{
    const agblib::agb::Rom rom = DiskRom();
    const std::unique_ptr<gsf::rip::Driver> driver = DriverOf(rom, DiskGames());
    XSFLIB_REQUIRE(driver != nullptr);

    const std::optional<gsf::rip::StartMark> first = driver->MarkOfStart(0);
    const std::optional<gsf::rip::StartMark> second = driver->MarkOfStart(4);
    const std::optional<gsf::rip::StartMark> note = driver->MarkOfStart(5);

    XSFLIB_REQUIRE(first && second && note);
    XSFLIB_CHECK(first->frames == 2 && second->frames == 3 && note->frames == 4);
    XSFLIB_CHECK(first->address == cart::kRam && first->bytes[0x10] == disk::kLoopingSong);
}

} // namespace

int main()
{
    TestDetection();
    TestDetectionErrors();
    TestStub();
    TestFirstGenerationStub();
    TestStubOfStates();
    TestStubOfDisk();
    TestSongTable();
    TestSongTableOfDisk();
    TestKeptSpans();
    TestKeptClips();
    TestTimings();
    TestTimingsOfDisk();
    TestMarkOfStart();
    TestMarkOfStartOfDisk();

    return xsflib::testing::Summary("Classic NES Series");
}
