// SPDX-License-Identifier: MIT

// Tests of the pieces of a rip (rip/rip.h): the stub's place, the coverage's length, the trim, the check of the timed
// DMAs and the set's files.

#include "rip/rip.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "agblib/agb/files.h"
#include "agblib/agb/gba.h"
#include "agblib/agb/rom.h"
#include "agblib/agb/system.h"
#include "agblib/testing/agb_cart.h"
#include "seqlib/file_name.h"
#include "xsflib/bytes.h"
#include "xsflib/rip/length.h"
#include "xsflib/testing/check.h"

#include "gsf/gsf_file.h"
#include "rip/cartridge.h"
#include "rip/driver.h"
#include "rip/model.h"
#include "rip/stub.h"

namespace
{

using agblib::agb::kRomBase;
using agblib::agb::Utf8;
using agblib::testing::agb_files::TempPath;
using gsf::rip::Operation;
using gsf::rip::SetImage;
using gsf::rip::StubPlan;

// A plan with one call at the start, one in the vertical blank's handler and one each frame.
StubPlan SmallPlan()
{
    StubPlan plan;
    plan.start = {Operation::Call(0x08000201, {{1}, {0, true}})};
    plan.handlers = {{gsf::rip::kIrqVblank, {Operation::Call(0x08000301)}}};
    plan.frame = {Operation::Call(0x08000401)};

    return plan;
}

// A driver of one song that plays a plan.
class PlanDriver : public gsf::rip::Driver
{
public:
    explicit PlanDriver(StubPlan plan = SmallPlan()) : plan_(std::move(plan))
    {
    }

    std::string Name() const override
    {
        return "a plan driver";
    }

    const std::vector<std::string>& Log() const override
    {
        return log_;
    }

    int SongCount() const override
    {
        return 1;
    }

    bool HasSong(int song) const override
    {
        return song == 0;
    }

    StubPlan Plan() const override
    {
        return plan_;
    }

    std::optional<xsflib::rip::Timing> SongTiming(int) const override
    {
        return std::nullopt;
    }

private:
    StubPlan plan_;
    std::vector<std::string> log_;
};

// A driver without a plan, whose stub boots the game.
class BootDriver : public PlanDriver
{
public:
    BootDriver() : PlanDriver(StubPlan{})
    {
    }

    std::optional<gsf::rip::Stub> ReadyStub(uint32_t address) const override
    {
        gsf::rip::BootPlan plan;
        plan.loader_source = kRomBase + 0x200;
        plan.loader = 0x03007400;
        plan.hook_word = 0x03007454;
        plan.continuation = 0x060076E8;
        return gsf::rip::BuildBootStub(plan, address);
    }
};

// PlaceStub() with a driver of `plan`.
std::optional<SetImage> PlacePlan(const std::vector<uint8_t>& rom, const StubPlan& plan, uint32_t first_song,
                                  std::string& error)
{
    return gsf::rip::PlaceStub(rom, PlanDriver(plan), plan, first_song, error);
}

// StubInImage() with a driver of SmallPlan().
bool SmallStubInImage(size_t size)
{
    return gsf::rip::StubInImage(size, PlanDriver(), SmallPlan());
}

void TestPlaceStubAfterImage()
{
    // An image whose size isn't a multiple of 4: the stub starts at the next multiple.
    const std::vector<uint8_t> rom(0x1001, 0x55);
    std::string error;

    const std::optional<SetImage> set = PlacePlan(rom, SmallPlan(), 2, error);

    XSFLIB_REQUIRE(set.has_value());
    XSFLIB_CHECK(set->stub.address == kRomBase + 0x1004);
    XSFLIB_CHECK(set->image.size() == 0x1004 + set->stub.code.size());
    XSFLIB_CHECK(!SmallStubInImage(rom.size()));
    XSFLIB_CHECK(set->image[0x1000] == 0x55 && set->image[0x1001] == 0 && set->image[4] == 0x55);
    XSFLIB_CHECK(xsflib::LoadLe32(set->image.data()) == gsf::rip::BranchWord(kRomBase, kRomBase + 0x1004));

    // The first song goes in the header's reserved bytes at 0xBE. The bytes around them stay the game's.
    XSFLIB_CHECK(xsflib::LoadLe16(&set->image[gsf::rip::kSongAddress - kRomBase]) == 2);
    XSFLIB_CHECK(set->image[0xBD] == 0x55 && set->image[0xC0] == 0x55);

    // A song above 16 bits doesn't fit.
    XSFLIB_CHECK(!PlacePlan(rom, SmallPlan(), 0x10000, error) && error.find("65535") != std::string::npos);
}

void TestMiniOfLargeImage()
{
    // An image of 16 MiB puts the stub at 0x09000000. The GSF description asks that the mini's address start with the
    // high byte of its start, 0x08. It still does.
    const std::vector<uint8_t> rom(0x01000000, 0x66);
    std::string error;
    const std::optional<SetImage> set = PlacePlan(rom, SmallPlan(), 7, error);
    XSFLIB_REQUIRE(set.has_value());
    XSFLIB_CHECK(set->stub.address == 0x09000000);
    XSFLIB_CHECK(xsflib::LoadLe16(&set->image[0xBE]) == 7);

    xsflib::psf::PsfFile psf;
    XSFLIB_REQUIRE(!xsflib::psf::ParsePsf(gsf::rip::MiniFile(7, "game.gsflib", {}), psf));
    XSFLIB_CHECK(psf.program == gsf::SectionProgram({.entry = kRomBase, .address = 0x080000BE, .data = {7, 0}}));

    // A mini can't store a song above 16 bits.
    bool threw = false;
    try
    {
        gsf::rip::MiniFile(0x10000, "game.gsflib", {});
    }
    catch (const std::logic_error&)
    {
        threw = true;
    }

    XSFLIB_CHECK(threw);
}

// A driver's ready stub goes where its plan's stub would go. The model's runs of its empty plan read nothing.
void TestReadyStub()
{
    const BootDriver driver;
    const StubPlan plan = driver.Plan();
    const std::vector<uint8_t> image(0x1001, 0x55);
    agblib::agb::Rom rom;
    rom.Assign(image);
    std::string error;

    const std::optional<SetImage> set = gsf::rip::PlaceStub(image, driver, plan, 2, error);
    const gsf::rip::Coverage coverage = gsf::rip::CoverSong(rom, driver, plan, 0, 60);

    XSFLIB_REQUIRE(set.has_value());
    XSFLIB_CHECK(set->stub.address == kRomBase + 0x1004);
    XSFLIB_CHECK(set->stub.code == driver.ReadyStub(kRomBase + 0x1004)->code);
    XSFLIB_CHECK(xsflib::LoadLe32(set->image.data()) == gsf::rip::BranchWord(kRomBase, kRomBase + 0x1004));
    XSFLIB_CHECK(set->image[0xBE] == 2);
    XSFLIB_CHECK(std::all_of(coverage.reads.begin(), coverage.reads.end(), [](uint8_t mark) { return mark == 0; }));
    XSFLIB_CHECK(coverage.dmas.empty());

    // The room for the stub is the size of the ready stub: less than the empty plan's stub takes.
    const uint32_t size = uint32_t(set->stub.code.size());
    XSFLIB_REQUIRE(size < gsf::rip::StubSize(plan));
    XSFLIB_CHECK(!gsf::rip::StubInImage(agblib::agb::kMaxRomSize - size, driver, plan));
    XSFLIB_CHECK(gsf::rip::StubInImage(agblib::agb::kMaxRomSize - size, PlanDriver(plan), plan));
    XSFLIB_CHECK(gsf::rip::StubInImage(agblib::agb::kMaxRomSize - size + 4, driver, plan));
}

void TestPlaceStubInPadding()
{
    // A full 32 MiB image puts the stub in the padding at its end. One with too little padding has no room.
    std::vector<uint8_t> rom(agblib::agb::kMaxRomSize, 0xFF);
    for (size_t i = 0; i < 0x1FFF001; i++)
    {
        rom[i] = 0x11;
    }

    std::string error;

    const std::optional<SetImage> set = PlacePlan(rom, SmallPlan(), 0, error);

    // A constant that equals an address in the stub takes a word of the pool of its own, wherever the stub goes.
    StubPlan shared = SmallPlan();
    shared.start.push_back(Operation::Call(0x08000201, {{kRomBase + 0x1FFF004}, {kRomBase + 0x1FFF008}}));
    const std::optional<SetImage> placed = PlacePlan(rom, shared, 0, error);

    // An image that ends in data puts the stub in its longest run of 0x00 or 0xFF. A longer run of another value isn't
    // padding.
    std::vector<uint8_t> data(agblib::agb::kMaxRomSize, 0x11);
    std::fill(data.begin() + 0x100001, data.begin() + 0x101000, 0x00);
    std::fill(data.begin() + 0x1000000, data.begin() + 0x1100000, 0x22);
    std::fill(data.begin() + 0x1800000, data.begin() + 0x1800800, 0xFF);
    std::fill(data.end() - 3, data.end(), 0xFF);
    const std::optional<SetImage> inside = PlacePlan(data, SmallPlan(), 0, error);

    // The longest run is too short for the stub.
    std::fill(data.begin() + 0x100001, data.begin() + 0x101000, 0x11);
    std::fill(data.begin() + 0x1800000, data.begin() + 0x1800800, 0x11);
    std::fill(data.begin() + 0x1800000, data.begin() + 0x1800020, 0xFF);
    const std::optional<SetImage> none = PlacePlan(data, SmallPlan(), 0, error);

    XSFLIB_REQUIRE(set.has_value());
    XSFLIB_CHECK(set->stub.address == kRomBase + 0x1FFF004);
    XSFLIB_CHECK(SmallStubInImage(rom.size()));
    XSFLIB_CHECK(set->image.size() == agblib::agb::kMaxRomSize);
    XSFLIB_CHECK(set->stub.code.size() == gsf::rip::StubSize(SmallPlan()));
    XSFLIB_REQUIRE(placed.has_value());
    XSFLIB_CHECK(placed->stub.code.size() == gsf::rip::StubSize(shared));
    XSFLIB_REQUIRE(inside.has_value());
    XSFLIB_CHECK(inside->stub.address == kRomBase + 0x100004);
    XSFLIB_CHECK(inside->image.size() == agblib::agb::kMaxRomSize && inside->image[0x1FFFFFF] == 0xFF);
    XSFLIB_CHECK(!none && error.find("no room") != std::string::npos);
}

void TestCoverageFrames()
{
    // A loop of 60 s plays 60 s, a fade of 10 s, 30 s more and the margin. A song that ends plays its length and the
    // margin. A song without a timing plays 300 s and the margin.
    xsflib::rip::Timing loop;
    loop.length_ms = 60000;
    loop.fade_ms = 10000;
    xsflib::rip::Timing end;
    end.length_ms = 5000;

    XSFLIB_CHECK(gsf::rip::CoverageFrames(loop, 10) == uint64_t(std::ceil(110 * agblib::agb::kFrameRate)));
    XSFLIB_CHECK(gsf::rip::CoverageFrames(end, 10) == uint64_t(std::ceil(15 * agblib::agb::kFrameRate)));
    XSFLIB_CHECK(gsf::rip::CoverageFrames(std::nullopt, 0) == uint64_t(std::ceil(300 * agblib::agb::kFrameRate)));
}

void TestTrim()
{
    const std::vector<uint8_t> rom(0x400, 0x77);
    std::string error;
    std::optional<SetImage> set = PlacePlan(rom, SmallPlan(), 0, error);
    XSFLIB_REQUIRE(set.has_value());
    std::vector<uint8_t> reads(0x300);
    reads[0x200] = 1;
    reads[0x2FF] = 1;
    std::vector<uint8_t> all;
    gsf::rip::AddReads(all, reads);

    const uint64_t kept = gsf::rip::Trim(*set, all);

    // The header with the song's number at its end, the bytes read and the stub stay. The rest are zeros.
    XSFLIB_CHECK(kept == gsf::rip::kHeaderSize + 2 + set->stub.code.size());
    XSFLIB_CHECK(set->image[gsf::rip::kSongAddress - kRomBase - 1] == 0x77 && set->image[gsf::rip::kHeaderSize] == 0);
    XSFLIB_CHECK(xsflib::LoadLe16(&set->image[gsf::rip::kSongAddress - kRomBase]) == 0);
    XSFLIB_CHECK(set->image[0x200] == 0x77 && set->image[0x201] == 0 && set->image[0x2FF] == 0x77);
    XSFLIB_CHECK(set->image[0x3FF] == 0);
    XSFLIB_CHECK(xsflib::LoadLe32(set->image.data()) == gsf::rip::BranchWord(kRomBase, set->stub.address));
    XSFLIB_CHECK(!gsf::rip::CheckReplacedBytes(*set, all));
}

void TestCheckReplacedBytes()
{
    std::vector<uint8_t> rom(agblib::agb::kMaxRomSize, 0xFF);
    rom[0x1000] = 0x11;
    std::string error;
    const std::optional<SetImage> set = PlacePlan(rom, SmallPlan(), 0, error);
    XSFLIB_REQUIRE(set.has_value());

    // A run that read the padding where the stub went.
    std::vector<uint8_t> reads(agblib::agb::kMaxRomSize);
    reads[set->stub.address - kRomBase + 8] = 1;
    XSFLIB_CHECK(gsf::rip::CheckReplacedBytes(*set, reads).has_value());

    // A run that read either byte where the song's number goes, but not the complement check before them.
    std::vector<uint8_t> header(0x100);
    header[0xBD] = 1;
    XSFLIB_CHECK(!gsf::rip::CheckReplacedBytes(*set, header));
    header[0xBE] = 1;
    XSFLIB_CHECK(gsf::rip::CheckReplacedBytes(*set, header).has_value());
    header[0xBE] = 0;
    header[0xBF] = 1;
    XSFLIB_CHECK(gsf::rip::CheckReplacedBytes(*set, header).has_value());

    // A run that read the first word, the branch to the stub.
    std::vector<uint8_t> first(0x10);
    first[3] = 1;
    XSFLIB_CHECK(gsf::rip::CheckReplacedBytes(*set, first).has_value());

    // A map shorter than the header checks the bytes it has.
    XSFLIB_CHECK(!gsf::rip::CheckReplacedBytes(*set, std::vector<uint8_t>(0xBF)));
}

void TestSongArtist()
{
    // A song's artist from the game's data goes into its mini's tags. An artist from the command line replaces it, and
    // an empty one adds nothing.
    xsflib::psf::Tags set_tags;
    set_tags["game"] = "Game";
    xsflib::psf::Tags command_line = set_tags;
    command_line["artist"] = "Command Line";

    const xsflib::psf::Tags from_game = gsf::rip::WithSongArtist(set_tags, "Composer");
    const xsflib::psf::Tags replaced = gsf::rip::WithSongArtist(command_line, "Composer");
    const xsflib::psf::Tags without = gsf::rip::WithSongArtist(set_tags, "");

    XSFLIB_CHECK(from_game.size() == 2 && from_game.at("artist") == "Composer" && from_game.at("game") == "Game");
    XSFLIB_CHECK(replaced == command_line);
    XSFLIB_CHECK(without == set_tags);
}

void TestSetFiles()
{
    const std::vector<uint8_t> rom(0x200, 0x33);
    std::string error;
    const std::optional<SetImage> set = PlacePlan(rom, SmallPlan(), 0, error);
    XSFLIB_REQUIRE(set.has_value());
    xsflib::psf::Tags tags;
    tags["title"] = "Song 9";

    const std::vector<uint8_t> mini = gsf::rip::MiniFile(9, "game.gsflib", tags);
    XSFLIB_REQUIRE(agblib::agb::WriteFile(Utf8(TempPath("game.gsflib")), gsf::rip::LibraryFile(*set, {}), error));
    XSFLIB_REQUIRE(agblib::agb::WriteFile(Utf8(TempPath("0009 Song 9.minigsf")), mini, error));

    // The mini's section: the cartridge's start, and the song's number at 0x080000BE. Its tags name the library.
    xsflib::psf::PsfFile psf;
    XSFLIB_REQUIRE(!xsflib::psf::ParsePsf(mini, psf));
    XSFLIB_CHECK(psf.program == gsf::SectionProgram({.entry = kRomBase, .address = 0x080000BE, .data = {9, 0}}));
    XSFLIB_CHECK(psf.tags.at("_lib") == "game.gsflib" && psf.tags.at("title") == "Song 9");

    agblib::agb::Rom set_rom;
    const bool loaded = set_rom.Load(Utf8(TempPath("0009 Song 9.minigsf")), error);

    // A library without a power-on word has no _power_on tag. One with a word names its address.
    SetImage with_word = *set;
    with_word.stub.power_on = 0x08000234;
    xsflib::psf::PsfFile library;
    xsflib::psf::PsfFile library_with_word;
    XSFLIB_REQUIRE(!xsflib::psf::ParsePsf(gsf::rip::LibraryFile(*set, {}), library));
    XSFLIB_REQUIRE(!xsflib::psf::ParsePsf(gsf::rip::LibraryFile(with_word, {}), library_with_word));
    XSFLIB_CHECK(library.tags.empty());
    XSFLIB_CHECK(library_with_word.tags.size() == 1 && library_with_word.tags.at("_power_on") == "0x08000234");

    // The set gives the library's image with the mini's song number.
    XSFLIB_REQUIRE(loaded);
    XSFLIB_CHECK(set_rom.GsfEntry() == kRomBase);
    std::vector<uint8_t> library_image = gsf::rip::CartridgeImage(set_rom);
    XSFLIB_REQUIRE(library_image.size() == set->image.size());
    XSFLIB_CHECK(library_image[0xBE] == 9 && library_image[0xBF] == 0);
    xsflib::StoreLe16(&library_image[gsf::rip::kSongAddress - kRomBase], 0);
    XSFLIB_CHECK(library_image == set->image);
}

void TestTimedDmas()
{
    // DMA 1 for FIFO A from 0x08000100, DMA 3 at the vertical blank from 0x08000300 (8 halfwords), DMA 2 for FIFO B
    // from the work memory, and an immediate DMA 3 from the cartridge. The last two aren't timed DMAs that read it.
    std::vector<uint8_t> image(0x400, 0x44);
    StubPlan plan;
    plan.start = {
        Operation::Store(0x040000BC, {kRomBase + 0x100}, 4),
        Operation::Store(0x040000C0, {0x040000A0}, 4),
        Operation::Store(0x040000C6, {0xB640}, 2),
        Operation::Store(0x040000C8, {0x03000000}, 4),
        Operation::Store(0x040000CC, {0x040000A4}, 4),
        Operation::Store(0x040000D2, {0xB640}, 2),
        Operation::Store(0x040000D4, {kRomBase + 0x200}, 4),
        Operation::Store(0x040000D8, {0x02000000}, 4),
        Operation::Store(0x040000DC, {4}, 2),
        Operation::Store(0x040000DE, {0x8000}, 2),
        Operation::Store(0x040000D4, {kRomBase + 0x300}, 4),
        Operation::Store(0x040000DC, {8}, 2),
        Operation::Store(0x040000DE, {0x9000}, 2),
    };
    agblib::agb::Rom rom;
    rom.Assign(image);

    gsf::rip::ModelRun run(rom, plan, 0, nullptr);

    XSFLIB_REQUIRE(run.TimedDmas().size() == 2);
    XSFLIB_CHECK(run.TimedDmaStarts() == 2);
    const gsf::rip::TimedDma fifo = *run.TimedDmas().begin();
    const gsf::rip::TimedDma blank = *run.TimedDmas().rbegin();
    XSFLIB_CHECK(fifo.channel == 1 && fifo.source == kRomBase + 0x100 && fifo.control == 0xB640);
    XSFLIB_CHECK(blank.channel == 3 && blank.source == kRomBase + 0x300 && blank.count == 8);

    // A FIFO's transfer is four words. The blank's is its count of halfwords.
    const gsf::rip::DmaBytes fifo_bytes = gsf::rip::FirstTransfer(fifo);
    const gsf::rip::DmaBytes blank_bytes = gsf::rip::FirstTransfer(blank);
    XSFLIB_CHECK(fifo_bytes.offset == 0x100 && fifo_bytes.size == 16);
    XSFLIB_CHECK(blank_bytes.offset == 0x300 && blank_bytes.size == 16);

    // In the cartridge, a source that the control fixes or counts down still counts up: the same bytes as the blank's.
    // A FIFO's fixed source reads its four words up from the source too.
    gsf::rip::TimedDma fixed = blank;
    fixed.control = 0x9100;
    gsf::rip::TimedDma down = blank;
    down.control = 0x9080;
    gsf::rip::TimedDma fifo_fixed = fifo;
    fifo_fixed.control = 0xB740;
    XSFLIB_CHECK(gsf::rip::FirstTransfer(fixed).offset == 0x300 && gsf::rip::FirstTransfer(fixed).size == 16);
    XSFLIB_CHECK(gsf::rip::FirstTransfer(down).offset == 0x300 && gsf::rip::FirstTransfer(down).size == 16);
    XSFLIB_CHECK(gsf::rip::FirstTransfer(fifo_fixed).offset == 0x100 && gsf::rip::FirstTransfer(fifo_fixed).size == 16);

    // The trim has to keep each first transfer whole.
    std::string error;
    const std::optional<SetImage> set = PlacePlan(image, SmallPlan(), 0, error);
    XSFLIB_REQUIRE(set.has_value());
    std::vector<uint8_t> reads(0x400);
    std::fill_n(reads.begin() + 0x100, 16, uint8_t{1});
    std::fill_n(reads.begin() + 0x300, 16, uint8_t{1});
    XSFLIB_CHECK(!gsf::rip::CheckTimedDmas(*set, reads, run.TimedDmas()));
    reads[0x30F] = 0;
    const std::optional<std::string> cut = gsf::rip::CheckTimedDmas(*set, reads, run.TimedDmas());
    XSFLIB_CHECK(cut && cut->find("DMA 3") != std::string::npos && cut->find("0x0800030F") != std::string::npos);
}

void TestTimedDmaStarts()
{
    // DMA 1 for FIFO A, with repeat, and DMA 3 at the vertical blank, without. A write to the control of DMA 1 while it
    // runs starts nothing, and the new source stays unread. DMA 1 starts again once the code clears its enable bit. DMA
    // 3 may have ended its one transfer before any write. Each write that sets its enable bit counts as a start, twice
    // in one frame too.
    std::vector<uint8_t> image(0x400, 0x44);
    agblib::agb::Rom rom;
    rom.Assign(image);
    StubPlan plan;
    plan.start = {
        Operation::Store(0x040000BC, {kRomBase + 0x100}, 4), Operation::Store(0x040000C6, {0xB640}, 2),
        Operation::Store(0x040000BC, {kRomBase + 0x180}, 4), Operation::Store(0x040000C6, {0xB640}, 2),
        Operation::Store(0x040000D4, {kRomBase + 0x300}, 4), Operation::Store(0x040000DC, {8}, 2),
        Operation::Store(0x040000DE, {0x9000}, 2),           Operation::Store(0x040000D4, {kRomBase + 0x340}, 4),
        Operation::Store(0x040000DE, {0x9000}, 2),
    };
    gsf::rip::ModelRun run(rom, plan, 0, nullptr);
    const uint64_t starts_before_frame = run.TimedDmaStarts();

    run.Frame();
    agblib::agb::System& gba = run.Gba();
    gba.Store(0x040000BC, 4, kRomBase + 0x200);
    gba.Store(0x040000C6, 2, 0xB640);
    gba.Store(0x040000D4, 4, kRomBase + 0x320);
    gba.Store(0x040000DE, 2, 0x9000);
    gba.Store(0x040000C6, 2, 0x0000);
    gba.Store(0x040000C6, 2, 0xB640);

    XSFLIB_CHECK(starts_before_frame == 3);
    XSFLIB_CHECK(run.TimedDmaStarts() == 5);
    std::vector<std::pair<int, uint32_t>> started;
    for (const gsf::rip::TimedDma& dma : run.TimedDmas())
    {
        started.emplace_back(dma.channel, dma.source - kRomBase);
    }

    XSFLIB_CHECK(started ==
                 (std::vector<std::pair<int, uint32_t>>{{1, 0x100}, {1, 0x200}, {3, 0x300}, {3, 0x320}, {3, 0x340}}));
}

void TestTaggedTiming()
{
    // A song's last sound, where a profile gives it, replaces the end of its commands. A loop keeps its length.
    xsflib::rip::Timing loop;
    loop.length_ms = 100'004;
    loop.fade_ms = 7'000;
    xsflib::rip::Timing end;
    end.length_ms = 2'934;

    XSFLIB_CHECK(gsf::rip::TaggedTiming(end, 1'808).length_ms == 1'808);
    XSFLIB_CHECK(gsf::rip::TaggedTiming(end, std::nullopt).length_ms == 2'934);
    XSFLIB_CHECK(gsf::rip::TaggedTiming(loop, 1'808).length_ms == 100'004);
}

void TestTimingOfReport()
{
    // The report gives a loop's start, the end of its first pass and the end of two passes, in seconds. The timing
    // takes the last pass, in whole frames, and starts it two passes before the length.
    const double frame_ms = 1000.0 / agblib::agb::kFrameRate;
    const auto frames = [](double seconds)
    {
        return uint64_t(std::llround(seconds * agblib::agb::kFrameRate));
    };
    const auto loop_report = [](double start, double first_end, double seconds)
    {
        agblib::sequence_export::agb::SongReport report;
        report.ok = true;
        report.loop_start = start;
        report.loop_end = first_end;
        report.seconds = seconds;
        return report;
    };

    // A loop from 2 s with two passes of 3 s.
    const std::optional<xsflib::rip::Timing> loop = gsf::rip::TimingOfReport(loop_report(2.0, 5.0, 8.0));
    const xsflib::rip::Timing expected = xsflib::rip::PassesAt(frames(8.0), frames(8.0) - frames(5.0), frame_ms, 7'000);
    XSFLIB_REQUIRE(loop && loop->loop);
    XSFLIB_CHECK(loop->fade_ms == 7'000 && loop->length_ms == expected.length_ms && loop->loop == expected.loop);
    XSFLIB_CHECK(loop->loop->start_ms == loop->length_ms - 2 * loop->loop->length_ms);

    // A second pass longer than the first: the pass is the second, 3.5 s, and starts 7 s before the length.
    const std::optional<xsflib::rip::Timing> longer = gsf::rip::TimingOfReport(loop_report(2.0, 5.0, 8.5));
    XSFLIB_REQUIRE(longer && longer->loop);
    XSFLIB_CHECK(longer->loop->length_ms == xsflib::rip::EndAt(frames(8.5) - frames(5.0), frame_ms).length_ms);
    XSFLIB_CHECK(std::llabs(longer->loop->length_ms - 3'500) <= 17);
    XSFLIB_CHECK(longer->loop->start_ms == longer->length_ms - 2 * longer->loop->length_ms);

    // A loop with no intro whose first pass is 2 frames shorter than the second: its two passes would start 33 ms
    // before the analysis, under the 50 ms of kShortFirstPassMs. The pass starts at 0. Four frames, 67 ms, give no
    // pass.
    const double frame_s = 1.0 / agblib::agb::kFrameRate;
    const std::optional<xsflib::rip::Timing> early =
        gsf::rip::TimingOfReport(loop_report(0.0, 178 * frame_s, 358 * frame_s));
    XSFLIB_REQUIRE(early && early->loop);
    XSFLIB_CHECK(early->loop->start_ms == 0);
    XSFLIB_CHECK(early->loop->length_ms == xsflib::rip::EndAt(180, frame_ms).length_ms);
    XSFLIB_CHECK(early->length_ms == xsflib::rip::EndAt(358, frame_ms).length_ms);
    const std::optional<xsflib::rip::Timing> too_early =
        gsf::rip::TimingOfReport(loop_report(0.0, 176 * frame_s, 356 * frame_s));
    XSFLIB_REQUIRE(too_early);
    XSFLIB_CHECK(!too_early->loop && too_early->fade_ms == 7'000);

    // A first pass far shorter than the second gives no pass.
    const std::optional<xsflib::rip::Timing> uneven = gsf::rip::TimingOfReport(loop_report(2.0, 5.0, 11.0));
    XSFLIB_REQUIRE(uneven);
    XSFLIB_CHECK(!uneven->loop && uneven->fade_ms == 7'000);

    // A song that ends ends at its end, with no tail.
    agblib::sequence_export::agb::SongReport end_report;
    end_report.ok = true;
    end_report.seconds = 2.5;
    const std::optional<xsflib::rip::Timing> end = gsf::rip::TimingOfReport(end_report);
    XSFLIB_REQUIRE(end);
    XSFLIB_CHECK(end->fade_ms == 0 && !end->loop &&
                 end->length_ms == xsflib::rip::EndAt(frames(2.5), frame_ms).length_ms);
}

void TestNames()
{
    // The names of the minis and of the sets' folders keep a title's spaces and punctuation. Only the characters that a
    // file system refuses become '_', and a final dot or space.
    XSFLIB_CHECK(seqlib::SafeFileName("Title Screen, Circus Act 1") == "Title Screen, Circus Act 1");
    XSFLIB_CHECK(seqlib::SafeFileName("A/B: C?.") == "A_B_ C__");

    // "AGB-", the game code and its region, from made-up game codes. A last letter that names no region adds none.
    XSFLIB_CHECK(gsf::rip::ProductCode("ZZZP") == "AGB-ZZZP-EUR");
    XSFLIB_CHECK(gsf::rip::ProductCode("ZZZE") == "AGB-ZZZE-USA");
    XSFLIB_CHECK(gsf::rip::ProductCode("ZZZJ") == "AGB-ZZZJ-JPN");
    XSFLIB_CHECK(gsf::rip::ProductCode("ZZZX") == "AGB-ZZZX");
    XSFLIB_CHECK(gsf::rip::ProductCode("AB C").empty() && gsf::rip::ProductCode("").empty());
}

void TestMarkCodeSpan()
{
    // Routines at 0x100 and 0x200, with a tail of 0x100. The span runs from the lowest routine to the last read within
    // the tail. A read past the tail stays as it is and doesn't move the span's end.
    std::vector<uint8_t> reads(0x800);
    reads[0x210] = 1;
    reads[0x2F0] = 1;
    reads[0x380] = 1;
    gsf::rip::MarkCodeSpan(reads, {kRomBase + 0x201, kRomBase + 0x101}, 0x100);

    XSFLIB_CHECK(reads[0xFF] == 0);
    XSFLIB_CHECK(std::all_of(reads.begin() + 0x100, reads.begin() + 0x2F1, [](uint8_t mark) { return mark == 1; }));
    XSFLIB_CHECK(reads[0x2F1] == 0 && reads[0x37F] == 0 && reads[0x380] == 1);

    // A routine outside the cartridge marks nothing.
    std::vector<uint8_t> other(0x800);
    other[0x110] = 1;
    gsf::rip::MarkCodeSpan(other, {0x03000001, kRomBase + 0x101}, 0x100);

    XSFLIB_CHECK(std::count(other.begin(), other.end(), 1) == 1);
}

} // namespace

int main()
{
    TestPlaceStubAfterImage();
    TestMiniOfLargeImage();
    TestReadyStub();
    TestPlaceStubInPadding();
    TestCoverageFrames();
    TestTrim();
    TestCheckReplacedBytes();
    TestSongArtist();
    TestSetFiles();
    TestTimedDmas();
    TestTimedDmaStarts();
    TestTaggedTiming();
    TestTimingOfReport();
    TestNames();
    TestMarkCodeSpan();

    return xsflib::testing::Summary("rip");
}
