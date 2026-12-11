// SPDX-License-Identifier: MIT

// Tests of the stub (rip/stub.h) and of the model's runs of its plan (rip/model.h). The stub runs on ntdlib's ARM
// interpreter, with routines that record their calls in the work memory.

#include "rip/stub.h"

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <utility>
#include <vector>

#include "agblib/agb/rom.h"
#include "agblib/agb/system.h"
#include "agblib/testing/agb_cart.h"
#include "ntdlib/arm/assembler.h"
#include "ntdlib/arm/cpu.h"
#include "xsflib/testing/check.h"

#include "rip/model.h"

namespace
{

using agblib::agb::kEwramBase;
using agblib::agb::kRomBase;
using agblib::testing::agb_files::CartImage;
using gsf::rip::InterruptHandler;
using gsf::rip::Operation;
using gsf::rip::StubPlan;
using gsf::rip::Value;

// The test's routines, in ARM. Record stores r0 and r1 at kRecorded. Each count adds 1 to its word.
constexpr uint32_t kRecord = kRomBase + 0x200;
constexpr uint32_t kCountVblank = kRomBase + 0x240;
constexpr uint32_t kCountTimer = kRomBase + 0x280;
constexpr uint32_t kCountFrame = kRomBase + 0x2C0;
constexpr uint32_t kData = kRomBase + 0x300; // the bytes 1 to 16

// A Thumb routine that stores r0 at kThumbStored and returns with pop {pc}. The return stays in Thumb state.
constexpr uint32_t kThumbStore = kRomBase + 0x380;
// An ARM routine that stores IME at kOnceIme.
constexpr uint32_t kRecordIme = kRomBase + 0x390;
constexpr uint32_t kStubAddress = kRomBase + 0x400;
constexpr uint32_t kImageSize = 0x800;

constexpr uint32_t kRecorded = kEwramBase + 0x100;
constexpr uint32_t kVblanks = kEwramBase + 0x110;
constexpr uint32_t kTimers = kEwramBase + 0x114;
constexpr uint32_t kFrames = kEwramBase + 0x118;
constexpr uint32_t kThumbStored = kEwramBase + 0x11C;
constexpr uint32_t kOnceIme = kEwramBase + 0x120;

constexpr uint32_t kSong = 3;

// The boot stub's tests: the loader of a game that the stub unpacks, the bytes that the hook writes, what the loader
// records, and the two frames of words that the loader's exit loads.
constexpr uint32_t kLoaderSource = kRomBase + 0x3C0;
constexpr uint32_t kLoader = agblib::agb::kIwramBase + 0x7400;
constexpr uint32_t kPatched = kEwramBase + 0x1001;
constexpr uint32_t kOtherPatched = kEwramBase + 0x2000;
constexpr uint32_t kAtLoader = kEwramBase + 0x130;
constexpr uint32_t kExitFrames = kEwramBase + 0x180;

// A routine at `address` that adds 1 to the word at `word`.
std::vector<uint8_t> Counter(uint32_t address, uint32_t word)
{
    ntdlib::arm::ArmAssembler a(address);
    a.LoadConstant(12, word);
    a.Ldr(1, 12);
    a.Add(1, 1, 1);
    a.Str(1, 12);
    a.Bx(ntdlib::arm::kLr);

    return a.Finish();
}

// The test's image, with `song` where a mini stores the song's number.
CartImage TestImage(uint32_t song = kSong)
{
    CartImage image(kImageSize);
    image.Put16(gsf::rip::kSongAddress, uint16_t(song));

    ntdlib::arm::ArmAssembler record(kRecord);
    record.LoadConstant(12, kRecorded);
    record.Str(0, 12);
    record.Str(1, 12, 4);
    record.Bx(ntdlib::arm::kLr);
    image.PutBytes(kRecord, record.Finish());

    image.PutBytes(kCountVblank, Counter(kCountVblank, kVblanks));
    image.PutBytes(kCountTimer, Counter(kCountTimer, kTimers));
    image.PutBytes(kCountFrame, Counter(kCountFrame, kFrames));
    for (uint32_t i = 0; i < 16; i++)
    {
        image.Put8(kData + i, uint8_t(i + 1));
    }

    ntdlib::arm::ArmAssembler ime(kRecordIme);
    ime.LoadConstant(12, 0x04000208);
    ime.Ldrh(0, 12);
    ime.LoadConstant(12, kOnceIme);
    ime.Str(0, 12);
    ime.Bx(ntdlib::arm::kLr);
    image.PutBytes(kRecordIme, ime.Finish());

    // push {lr}; ldr r1, [pc, #4]; str r0, [r1]; pop {pc}; then the word.
    image.PutHalfwords(kThumbStore,
                       {0xB500, 0x4901, 0x6008, 0xBD00, uint16_t(kThumbStored), uint16_t(kThumbStored >> 16)});

    return image;
}

// Two stores, the second from a table, a copy of words and one of bytes, a Thumb call, two calls whose routines come
// from a table, the second skipped, and a call with the song's number. The vertical blank and timer 1 count.
StubPlan TestPlan()
{
    StubPlan plan;
    plan.start = {
        Operation::Store(kEwramBase + 0x200, {7}, 4),
        Operation::Store(kEwramBase + 0x204, gsf::rip::SongTable({10, 20, 30, 40}), 2),
        Operation::Copy(kData, kEwramBase + 0x300, 8),
        Operation::Copy(kData + 1, kEwramBase + 0x310, 3),
        Operation::Call(kThumbStore | 1, {{0, true}}),
        Operation::CallFromTable({0, 0, 0, kThumbStore | 1}, {{100, true}}),
        Operation::CallFromTable({kThumbStore | 1, 0, 0, 0}, {{200}}),
        Operation::Call(kRecord, {{5}, {1, true}}),
    };
    plan.interrupts = gsf::rip::kIrqVblank | gsf::rip::kIrqTimer1;
    plan.handlers = {
        {gsf::rip::kIrqVblank, {Operation::Call(kCountVblank)}},
        {gsf::rip::kIrqTimer1, {Operation::Call(kCountTimer)}, 2.5},
    };
    plan.frame = {Operation::Call(kCountFrame)};

    return plan;
}

// `image` with `stub` in place. Throws std::out_of_range if the stub runs past the image.
agblib::agb::Rom RomWithStub(CartImage image, const gsf::rip::Stub& stub)
{
    if (stub.address - kRomBase + stub.code.size() > kImageSize)
    {
        throw std::out_of_range("the stub runs past the test's image");
    }

    image.PutBytes(stub.address, stub.code);

    return image.ToRom();
}

// The stub of `plan` in `image`, and a console with the cartridge.
struct StubOnConsole
{
    explicit StubOnConsole(const StubPlan& plan, CartImage image = TestImage())
        : stub(gsf::rip::BuildStub(plan, kStubAddress)), rom(RomWithStub(std::move(image), stub)), system(rom)
    {
    }

    gsf::rip::Stub stub;
    agblib::agb::Rom rom;
    agblib::agb::System system;
};

// Runs the stub's start on `system`, in system mode, up to the main loop's wait.
ntdlib::arm::StopReason RunStart(agblib::agb::System& system, const gsf::rip::Stub& stub)
{
    ntdlib::arm::Cpu& cpu = system.Cpu();
    cpu.Jump(stub.address, ntdlib::arm::Mode::kSystem);
    cpu.SetStopAddress(stub.loop);

    return cpu.Run(1'000'000);
}

void TestStart()
{
    StubOnConsole console(TestPlan());
    agblib::agb::System& system = console.system;

    const ntdlib::arm::StopReason reason = RunStart(system, console.stub);

    XSFLIB_CHECK(reason == ntdlib::arm::StopReason::kStopAddress);

    // The operations, in order: the song's number is the header's halfword at kSongAddress.
    XSFLIB_CHECK(system.Load(kEwramBase + 0x200, 4) == 7);
    XSFLIB_CHECK(system.Load(kEwramBase + 0x204, 4) == 40);
    XSFLIB_CHECK(system.Load(kEwramBase + 0x300, 4) == 0x04030201 && system.Load(kEwramBase + 0x304, 4) == 0x08070605);
    XSFLIB_CHECK(system.Load(kEwramBase + 0x310, 4) == 0x00040302);
    XSFLIB_CHECK(system.Load(kThumbStored, 4) == 100 + kSong);
    XSFLIB_CHECK(system.Load(kRecorded, 4) == 5 && system.Load(kRecorded + 4, 4) == 1 + kSong);

    // The handler is in place, and the interrupts are on: DISPSTAT's VBlank bit, IE, IME and the CPSR. SOUNDBIAS is
    // the BIOS's.
    const uint32_t handler = system.Load(gsf::rip::kIrqHandler, 4);
    XSFLIB_CHECK(handler > console.stub.loop && handler < console.stub.address + console.stub.code.size());
    XSFLIB_CHECK(system.Load(0x04000004, 2) == 0x0008);
    XSFLIB_CHECK(system.Load(0x04000200, 2) == 0x0011);
    XSFLIB_CHECK(system.Load(0x04000208, 2) == 1);
    XSFLIB_CHECK(system.Load(agblib::agb::kRegSoundBias, 2) == 0x0200);
    XSFLIB_CHECK((system.Cpu().Cpsr() & 0xFF) == 0x1F);
    XSFLIB_CHECK(system.Cpu().Reg(ntdlib::arm::kSp) == gsf::rip::kSystemStack);
}

void TestSongHalfword()
{
    // A plan without tables reads both bytes at kSongAddress as one halfword, and nothing after them: 0xFF at 0xC0 and
    // 0xC1 doesn't reach the number.
    CartImage image = TestImage(0x1234);
    image.Put16(kRomBase + 0xC0, 0xFFFF);
    StubPlan plan;
    plan.start = {Operation::Call(kRecord, {{5}, {1, true}})};
    StubOnConsole console(plan, image);
    agblib::agb::System& system = console.system;

    XSFLIB_CHECK(RunStart(system, console.stub) == ntdlib::arm::StopReason::kStopAddress);
    XSFLIB_CHECK(system.Load(kRecorded + 4, 4) == 1 + 0x1234);
}

void TestInterruptsAndLoop()
{
    StubOnConsole console(TestPlan());
    agblib::agb::System& system = console.system;
    ntdlib::arm::Cpu& cpu = system.Cpu();
    RunStart(system, console.stub);

    // The BIOS calls the handler in IRQ mode for a vertical blank and timer 1's interrupt, with timer 2's off in IE.
    system.Store(0x04000202, 2, 0x0031);
    cpu.SetCpsr(0x92);
    cpu.Call(system.Load(gsf::rip::kIrqHandler, 4), {}, 100'000);

    XSFLIB_CHECK(system.Load(kVblanks, 4) == 1 && system.Load(kTimers, 4) == 1);
    XSFLIB_CHECK(system.Load(0x04000202, 2) == 0x0011);
    XSFLIB_CHECK(system.Load(gsf::rip::kBiosIrqFlags, 2) == 0x0011);
    XSFLIB_CHECK((cpu.Cpsr() & 0xFF) == 0xD2);
    XSFLIB_CHECK(cpu.Reg(ntdlib::arm::kSp) == gsf::rip::kIrqStack);

    // The main loop waits with VBlankIntrWait, then runs the frame's operations.
    std::vector<uint32_t> calls;
    system.on_swi = [&](uint32_t number)
    {
        calls.push_back(number);
        if (calls.size() == 3)
        {
            cpu.Stop();
        }

        return true;
    };
    cpu.SetCpsr(0x1F);
    cpu.SetStopAddress(0xFFFFFFFF);
    const ntdlib::arm::StopReason reason = cpu.Run(1'000'000);

    XSFLIB_CHECK(reason == ntdlib::arm::StopReason::kStopped);
    XSFLIB_CHECK(calls == (std::vector<uint32_t>{5, 5, 5}));
    XSFLIB_CHECK(system.Load(kFrames, 4) == 2);
}

void TestModelRun()
{
    const agblib::agb::Rom rom = TestImage().ToRom();
    std::vector<uint8_t> reads;

    gsf::rip::ModelRun run(rom, TestPlan(), kSong, &reads);
    for (int i = 0; i < 3; i++)
    {
        run.Frame();
    }

    // Timer 1's handler runs 2.5 times a frame: 2, 3 and 2 times.
    XSFLIB_CHECK(run.Frames() == 3);
    XSFLIB_CHECK(run.Gba().Load(kRecorded + 4, 4) == 1 + kSong);
    XSFLIB_CHECK(run.Gba().Load(kThumbStored, 4) == 100 + kSong);
    XSFLIB_CHECK(run.Gba().Load(kEwramBase + 0x204, 4) == 40);
    XSFLIB_CHECK(run.Gba().Load(kEwramBase + 0x310, 4) == 0x00040302);
    XSFLIB_CHECK(run.Gba().Load(kVblanks, 4) == 3);
    XSFLIB_CHECK(run.Gba().Load(kTimers, 4) == 7);
    XSFLIB_CHECK(run.Gba().Load(kFrames, 4) == 3);

    // The reads cover the routines that ran and the bytes that the copies read, and nothing past the data.
    XSFLIB_REQUIRE(reads.size() >= kImageSize);
    XSFLIB_CHECK(reads[kRecord - kRomBase] && reads[kCountFrame - kRomBase]);
    XSFLIB_CHECK(reads[kData - kRomBase] && reads[kData + 7 - kRomBase] && !reads[kData + 8 - kRomBase]);
    XSFLIB_CHECK(!reads[kStubAddress - kRomBase]);
}

void TestStandIn()
{
    const agblib::agb::Rom rom = TestImage().ToRom();

    // A stand-in for timer 1's routine counts in its place.
    gsf::rip::ModelRun run(rom, TestPlan(), kSong, nullptr);
    int stood_in = 0;
    run.on_call = [&](agblib::agb::System&, uint32_t routine)
    {
        if (routine != kCountTimer)
        {
            return false;
        }

        stood_in++;
        return true;
    };
    run.Frame();
    run.Frame();

    XSFLIB_CHECK(stood_in == 5);
    XSFLIB_CHECK(run.Gba().Load(kTimers, 4) == 0);
}

void TestGameHandler()
{
    // The game's handler in place of the stub's, with timer 1's interrupt and no vertical blank's.
    StubPlan plan = TestPlan();
    plan.interrupts = gsf::rip::kIrqTimer1;
    plan.handlers = {{gsf::rip::kIrqTimer1, {Operation::Call(kCountTimer)}, 2.5}};
    plan.game_handler = kCountTimer;
    StubOnConsole console(plan);
    agblib::agb::System& system = console.system;
    ntdlib::arm::Cpu& cpu = system.Cpu();

    XSFLIB_CHECK(RunStart(system, console.stub) == ntdlib::arm::StopReason::kStopAddress);

    // The start runs as with the stub's handler. The game's handler is in place, with timer 1's interrupt on in IE and
    // nothing in DISPSTAT.
    XSFLIB_CHECK(system.Load(kEwramBase + 0x204, 4) == 40);
    XSFLIB_CHECK(system.Load(kRecorded, 4) == 5 && system.Load(kRecorded + 4, 4) == 1 + kSong);
    XSFLIB_CHECK(system.Load(gsf::rip::kIrqHandler, 4) == kCountTimer);
    XSFLIB_CHECK(system.Load(0x04000004, 2) == 0);
    XSFLIB_CHECK(system.Load(0x04000200, 2) == gsf::rip::kIrqTimer1);
    XSFLIB_CHECK(system.Load(0x04000208, 2) == 1);

    // The stub writes no handler. It's shorter than the same plan's stub with the stub's handler.
    StubPlan with_handler = plan;
    with_handler.game_handler = 0;
    XSFLIB_CHECK(console.stub.code.size() < gsf::rip::BuildStub(with_handler, kStubAddress).code.size());

    // The main loop waits with Halt for any interrupt, then runs the frame's operations.
    std::vector<uint32_t> calls;
    system.on_swi = [&](uint32_t number)
    {
        calls.push_back(number);
        if (calls.size() == 2)
        {
            cpu.Stop();
        }

        return true;
    };
    cpu.SetStopAddress(0xFFFFFFFF);

    XSFLIB_CHECK(cpu.Run(1'000'000) == ntdlib::arm::StopReason::kStopped);
    XSFLIB_CHECK(calls == (std::vector<uint32_t>{2, 2}));
    XSFLIB_CHECK(system.Load(kFrames, 4) == 1);

    // The model's runs still call each handler's operations as often as its interrupt comes.
    gsf::rip::ModelRun run(console.rom, plan, kSong, nullptr);
    run.Frame();
    run.Frame();

    XSFLIB_CHECK(run.Gba().Load(kTimers, 4) == 5);
}

// An operation marked `later_start` runs behind a test of the stub's power-on word: not at 1, as ripped, and at 0. The
// word follows the literal pool. A plan without a marked operation has no word, and the model runs a marked operation
// only at a later start.
void TestLaterStart()
{
    StubPlan plan;
    Operation later = Operation::Store(kEwramBase + 0x208, {9}, 4);
    later.later_start = true;
    plan.start = {Operation::Store(kEwramBase + 0x200, {7}, 4), later, Operation::Store(kEwramBase + 0x204, {8}, 4)};
    StubPlan unmarked = plan;
    unmarked.start[1].later_start = false;
    const gsf::rip::Stub stub = gsf::rip::BuildStub(plan, kStubAddress);
    const gsf::rip::Stub plain = gsf::rip::BuildStub(unmarked, kStubAddress);
    CartImage image = TestImage();
    image.PutBytes(stub.address, stub.code);
    const agblib::agb::Rom first_rom = image.ToRom();
    image.Put32(stub.power_on, 0);
    const agblib::agb::Rom later_rom = image.ToRom();

    agblib::agb::System first(first_rom);
    agblib::agb::System again(later_rom);
    const bool first_ran = RunStart(first, stub) == ntdlib::arm::StopReason::kStopAddress;
    const bool again_ran = RunStart(again, stub) == ntdlib::arm::StopReason::kStopAddress;
    gsf::rip::ModelRun first_model(first_rom, plan, kSong, nullptr);
    gsf::rip::ModelRun later_model(first_rom, plan, kSong, nullptr, false);

    XSFLIB_CHECK(stub.power_on > stub.loop && stub.power_on < stub.address + stub.code.size());
    XSFLIB_CHECK(stub.power_on % 4 == 0);
    XSFLIB_CHECK(first_rom.U32(stub.power_on) == gsf::rip::kPowerOnFirstMusic);
    XSFLIB_CHECK(plain.power_on == 0);
    XSFLIB_CHECK(first_ran && again_ran);
    XSFLIB_CHECK(first.Load(kEwramBase + 0x200, 4) == 7 && first.Load(kEwramBase + 0x204, 4) == 8);
    XSFLIB_CHECK(first.Load(kEwramBase + 0x208, 4) == 0);
    XSFLIB_CHECK(again.Load(kEwramBase + 0x200, 4) == 7 && again.Load(kEwramBase + 0x204, 4) == 8);
    XSFLIB_CHECK(again.Load(kEwramBase + 0x208, 4) == 9);
    XSFLIB_CHECK(first_model.Gba().Load(kEwramBase + 0x208, 4) == 0);
    XSFLIB_CHECK(later_model.Gba().Load(kEwramBase + 0x208, 4) == 9);
    XSFLIB_CHECK(later_model.Gba().Load(kEwramBase + 0x204, 4) == 8);
}

// `once` runs after the start, with the interrupts on, before the main loop. The model runs it in the first frame,
// before the handlers, where a stand-in can take its routines, and in no other frame.
void TestOnce()
{
    StubPlan plan = TestPlan();
    plan.once = {Operation::Call(kRecordIme), Operation::Call(kRecord, {{9}, {2}})};
    StubOnConsole console(plan);
    agblib::agb::System& system = console.system;

    XSFLIB_CHECK(RunStart(system, console.stub) == ntdlib::arm::StopReason::kStopAddress);
    XSFLIB_CHECK(system.Load(kOnceIme, 2) == 1);
    XSFLIB_CHECK(system.Load(kRecorded, 4) == 9 && system.Load(kRecorded + 4, 4) == 2);
    XSFLIB_CHECK(system.Load(kThumbStored, 4) == 100 + kSong);

    gsf::rip::ModelRun run(console.rom, plan, kSong, nullptr);
    std::vector<uint32_t> calls;
    run.on_call = [&](agblib::agb::System&, uint32_t routine)
    {
        calls.push_back(routine);
        return false;
    };

    XSFLIB_CHECK(run.Gba().Load(kRecorded, 4) == 5);
    run.Frame();
    run.Frame();

    XSFLIB_CHECK(run.Gba().Load(kRecorded, 4) == 9);
    XSFLIB_CHECK(calls ==
                 (std::vector<uint32_t>{kRecordIme, kRecord, kCountVblank, kCountTimer, kCountTimer, kCountFrame,
                                        kCountVblank, kCountTimer, kCountTimer, kCountTimer, kCountFrame}));
}

// The timed operations run once, at the end of the pass that the plan names, in the stub and in the model.
void TestTimedOperations()
{
    StubPlan plan = TestPlan();
    plan.timed = {3, {Operation::Call(kCountTimer), Operation::Call(kRecord, {{9}, {2}})}};
    StubOnConsole console(plan);
    agblib::agb::System& system = console.system;
    ntdlib::arm::Cpu& cpu = system.Cpu();
    XSFLIB_CHECK(RunStart(system, console.stub) == ntdlib::arm::StopReason::kStopAddress);

    // Each call of VBlankIntrWait starts a pass. At the start of passes 1 to 3, the operations haven't run. At the
    // start of pass 4, they have, and they don't run again.
    std::vector<uint32_t> counts;
    std::vector<uint32_t> records;
    system.on_swi = [&](uint32_t)
    {
        counts.push_back(system.Load(kTimers, 4));
        records.push_back(system.Load(kRecorded, 4));
        if (counts.size() == 8)
        {
            cpu.Stop();
        }

        return true;
    };
    cpu.SetStopAddress(0xFFFFFFFF);

    XSFLIB_CHECK(cpu.Run(1'000'000) == ntdlib::arm::StopReason::kStopped);
    XSFLIB_CHECK(counts == (std::vector<uint32_t>{0, 0, 0, 1, 1, 1, 1, 1}));
    XSFLIB_CHECK(records == (std::vector<uint32_t>{5, 5, 5, 9, 9, 9, 9, 9}));
    XSFLIB_CHECK(system.Load(kFrames, 4) == 7);

    gsf::rip::ModelRun run(console.rom, plan, kSong, nullptr);
    for (int i = 0; i < 2; i++)
    {
        run.Frame();
    }
    XSFLIB_CHECK(run.Gba().Load(kRecorded, 4) == 5);
    run.Frame();
    XSFLIB_CHECK(run.Gba().Load(kRecorded, 4) == 9);
    run.Gba().Store(kRecorded, 4, 7);
    run.Frame();
    XSFLIB_CHECK(run.Gba().Load(kRecorded, 4) == 7);
}

// A plan without timed operations to run assembles to the same stub as a plan without any.
void TestNoTimedOperations()
{
    const std::vector<uint8_t> plain = gsf::rip::BuildStub(TestPlan(), kStubAddress).code;
    StubPlan no_pass = TestPlan();
    no_pass.timed = {0, {Operation::Call(kCountTimer)}};
    StubPlan no_operations = TestPlan();
    no_operations.timed.passes = 3;

    XSFLIB_CHECK(gsf::rip::BuildStub(no_pass, kStubAddress).code == plain);
    XSFLIB_CHECK(gsf::rip::BuildStub(no_operations, kStubAddress).code == plain);
}

// The fade runs in the first passes, before the frame's work, with the words of its tables by pass, in the stub and in
// the model. The timed operations still run at their pass, with the fade's count of passes on the stack.
void TestFade()
{
    StubPlan plan = TestPlan();
    plan.fade = {
        Operation::Store(kEwramBase + 0x400, gsf::rip::PassTable({3, 5, 7}), 4),
        Operation::Call(kRecord, {{1}, gsf::rip::PassTable({10, 20, 30})}),
    };
    plan.timed = {4, {Operation::Call(kCountTimer)}};
    StubOnConsole console(plan);
    agblib::agb::System& system = console.system;
    ntdlib::arm::Cpu& cpu = system.Cpu();
    XSFLIB_CHECK(RunStart(system, console.stub) == ntdlib::arm::StopReason::kStopAddress);

    // At the start of each pass: the fade's store and record of the pass before, and the timed count.
    std::vector<uint32_t> stored;
    std::vector<uint32_t> records;
    std::vector<uint32_t> counts;
    system.on_swi = [&](uint32_t)
    {
        stored.push_back(system.Load(kEwramBase + 0x400, 4));
        records.push_back(system.Load(kRecorded + 4, 4));
        counts.push_back(system.Load(kTimers, 4));
        if (stored.size() == 6)
        {
            cpu.Stop();
        }

        return true;
    };
    cpu.SetStopAddress(0xFFFFFFFF);

    XSFLIB_CHECK(cpu.Run(1'000'000) == ntdlib::arm::StopReason::kStopped);
    XSFLIB_CHECK(stored == (std::vector<uint32_t>{0, 3, 5, 7, 7, 7}));
    XSFLIB_CHECK(records == (std::vector<uint32_t>{kSong + 1, 10, 20, 30, 30, 30}));
    XSFLIB_CHECK(counts == (std::vector<uint32_t>{0, 0, 0, 0, 1, 1}));
    XSFLIB_CHECK(system.Load(kFrames, 4) == 5);

    gsf::rip::ModelRun run(console.rom, plan, kSong, nullptr);
    std::vector<uint32_t> model_stored;
    for (int i = 0; i < 5; i++)
    {
        run.Frame();
        model_stored.push_back(run.Gba().Load(kEwramBase + 0x400, 4));
    }
    XSFLIB_CHECK(model_stored == (std::vector<uint32_t>{3, 5, 7, 7, 7}));
    XSFLIB_CHECK(run.Gba().Load(kRecorded + 4, 4) == 30);
}

// A fade's tables by pass have one length, and only a fade takes a value by pass.
void TestFadeErrors()
{
    StubPlan uneven = TestPlan();
    uneven.fade = {Operation::Call(kRecord, {gsf::rip::PassTable({1, 2}), gsf::rip::PassTable({1, 2, 3})})};
    StubPlan outside = TestPlan();
    outside.frame.push_back(Operation::Store(kEwramBase + 0x400, gsf::rip::PassTable({1}), 4));

    const auto throws = [](const StubPlan& plan)
    {
        try
        {
            gsf::rip::BuildStub(plan, kStubAddress);
        }
        catch (const std::logic_error&)
        {
            return true;
        }

        return false;
    };
    XSFLIB_CHECK(throws(uneven));
    XSFLIB_CHECK(throws(outside));
}

// A loader that a boot stub unpacks, as the test runs it.
struct TestLoader
{
    std::vector<uint8_t> code;
    uint32_t exit = 0;   // the instruction that leaves the loader
    uint32_t word = 0;   // a word after its code
    uint32_t second = 0; // where its first exit goes
    uint32_t stop = 0;   // where its last exit goes
};

// The loader records r0, r1, r4, r9 and the stack pointer at kAtLoader, and leaves with `exit_instruction`. The code at
// `second` clears the first patched byte, sets the flags of an equal comparison and goes to the exit again.
TestLoader MakeLoader(uint32_t exit_instruction)
{
    ntdlib::arm::ArmAssembler a(kLoader);
    const int exit = a.NewLabel();
    const int second = a.NewLabel();
    const int stop = a.NewLabel();
    const int word = a.NewLabel();
    a.LoadConstant(2, kAtLoader);
    a.Str(0, 2);
    a.Str(1, 2, 4);
    a.Str(4, 2, 8);
    a.Str(9, 2, 12);
    a.Str(ntdlib::arm::kSp, 2, 16);
    a.LoadConstant(5, kExitFrames);
    a.Bind(exit);
    a.Word(exit_instruction);
    a.Bind(second);
    a.LoadConstant(0, kPatched);
    a.Mov(1, 0);
    a.Strb(1, 0);
    a.Cmp(1, 0);
    a.B(exit);
    a.Bind(stop);
    a.B(stop);
    a.Pool();
    a.Bind(word);
    a.Word(0);

    TestLoader loader;
    loader.exit = a.Address(exit);
    loader.word = a.Address(word);
    loader.second = a.Address(second);
    loader.stop = a.Address(stop);
    loader.code = a.Finish();
    return loader;
}

// The plan of a boot stub without its loader words and the end of its hook. Song 3 has the bytes 0xAB, 0xCD and 0xEF.
gsf::rip::BootPlan TestBootPlan()
{
    gsf::rip::BootPlan plan;
    plan.loader_source = kLoaderSource;
    plan.loader = kLoader;
    plan.registers = {{4, 0x040000D4}, {9, 0x1F}, {10, 0x2A}};
    plan.patches = {{kPatched, {0x11, 0x22, 0x33, 0x44}}, {kOtherPatched, {0x55}}};
    plan.songs = {{1, 0, 0}, {2, 0, 0}, {3, 0, 0}, {0xAB, 0xCD, 0xEF}};
    plan.song_bytes = {kPatched + 1, kPatched + 3, kOtherPatched + 5};

    return plan;
}

// Runs `stub` on `system` up to the loader's stop. The BIOS call that unpacks the loader writes `loader` and changes
// r0 and r1. Returns the arguments of the BIOS calls, with their numbers.
std::vector<uint32_t> RunBoot(agblib::agb::System& system, const gsf::rip::Stub& stub, const TestLoader& loader)
{
    ntdlib::arm::Cpu& cpu = system.Cpu();
    std::vector<uint32_t> calls;
    const auto unpack = [&](ntdlib::arm::Cpu&, uint32_t comment)
    {
        calls.insert(calls.end(), {comment >> 16, cpu.Reg(0), cpu.Reg(1)});
        for (size_t i = 0; i < loader.code.size(); i++)
        {
            system.Store(kLoader + uint32_t(i), 1, loader.code[i]);
        }
        cpu.SetReg(0, 0xDEAD);
        cpu.SetReg(1, 0xBEEF);

        return true;
    };
    cpu.SetSwiHandler(unpack);
    cpu.Jump(stub.address, ntdlib::arm::Mode::kSystem);
    cpu.SetStopAddress(loader.stop);
    XSFLIB_CHECK(cpu.Run(1'000'000) == ntdlib::arm::StopReason::kStopAddress);

    return calls;
}

// Checks what a boot stub of TestBootPlan() leaves: the registers and the stacks at the loader, and the bytes that the
// hook wrote.
void CheckBoot(agblib::agb::System& system, const std::vector<uint32_t>& calls)
{
    XSFLIB_CHECK(calls == (std::vector<uint32_t>{0x11, kLoaderSource, kLoader}));
    XSFLIB_CHECK(system.Load(kAtLoader, 4) == kLoaderSource && system.Load(kAtLoader + 4, 4) == kLoader);
    XSFLIB_CHECK(system.Load(kAtLoader + 8, 4) == 0x040000D4 && system.Load(kAtLoader + 12, 4) == 0x1F);
    XSFLIB_CHECK(system.Load(kAtLoader + 16, 4) == gsf::rip::kSystemStack);

    XSFLIB_CHECK(system.Load(kPatched, 1) == 0x11 && system.Load(kPatched + 1, 1) == 0xAB);
    XSFLIB_CHECK(system.Load(kPatched + 2, 1) == 0x33 && system.Load(kPatched + 3, 1) == 0xCD);
    XSFLIB_CHECK(system.Load(kPatched - 1, 1) == 0 && system.Load(kPatched + 4, 1) == 0);
    XSFLIB_CHECK(system.Load(kOtherPatched, 4) == 0x55 && system.Load(kOtherPatched + 5, 1) == 0xEF);
    XSFLIB_CHECK(system.Load(kOtherPatched + 6, 1) == 0);

    // System mode, with the interrupts on in the CPSR, and the stacks of the other modes.
    ntdlib::arm::Cpu& cpu = system.Cpu();
    XSFLIB_CHECK((cpu.Cpsr() & 0xFF) == 0x1F);
    cpu.SetCpsr(0x12);
    XSFLIB_CHECK(cpu.Reg(ntdlib::arm::kSp) == gsf::rip::kIrqStack);
    cpu.SetCpsr(0x13);
    XSFLIB_CHECK(cpu.Reg(ntdlib::arm::kSp) == gsf::rip::kSupervisorStack);
    cpu.SetCpsr(0x1F);
}

// A hook that replaces the loader's exit instruction runs at each exit, and ends with that instruction.
void TestBootStubExit()
{
    constexpr uint32_t kExit = 0xE8B58600; // ldm r5!, {r9, r10, pc}
    const TestLoader loader = MakeLoader(kExit);
    gsf::rip::BootPlan plan = TestBootPlan();
    plan.exit_instruction = kExit;
    plan.loader_words = {{loader.exit, 0xE59FF000 | (loader.word - (loader.exit + 8))}}; // ldr pc, the word
    plan.hook_word = loader.word;
    const gsf::rip::Stub stub = gsf::rip::BuildBootStub(plan, kStubAddress);
    const agblib::agb::Rom rom = RomWithStub(TestImage(), stub);
    agblib::agb::System system(rom);
    const uint32_t frames[] = {1, 2, loader.second, 0x99, 0xAA, loader.stop};
    for (uint32_t i = 0; i < 6; i++)
    {
        system.Store(kExitFrames + 4 * i, 4, frames[i]);
    }

    const std::vector<uint32_t> calls = RunBoot(system, stub, loader);
    const uint32_t flags = system.Cpu().Cpsr() & 0xF0000000;

    CheckBoot(system, calls);
    XSFLIB_CHECK(flags == 0x60000000); // the comparison's Z and C
    XSFLIB_CHECK(system.Cpu().Reg(9) == 0x99 && system.Cpu().Reg(10) == 0xAA);
    XSFLIB_CHECK(system.Cpu().Reg(5) == kExitFrames + 24);
    XSFLIB_CHECK(system.Cpu().Reg(ntdlib::arm::kSp) == gsf::rip::kSystemStack);
    XSFLIB_CHECK(stub.address == kStubAddress && stub.loop == 0 && stub.power_on == 0);
    XSFLIB_CHECK(gsf::rip::BuildBootStub(plan, kRomBase + 0x1FFF000).code.size() == stub.code.size());
}

// A hook that a word of the loader leads to saves r9 and r10, and goes to the address that the word had.
void TestBootStubContinuation()
{
    TestLoader loader = MakeLoader(0);
    loader = MakeLoader(0xE59FF000 | (loader.word - (loader.exit + 8))); // ldr pc, the word
    gsf::rip::BootPlan plan = TestBootPlan();
    plan.continuation = loader.stop;
    plan.hook_word = loader.word;
    const gsf::rip::Stub stub = gsf::rip::BuildBootStub(plan, kStubAddress);
    const agblib::agb::Rom rom = RomWithStub(TestImage(), stub);
    agblib::agb::System system(rom);

    const std::vector<uint32_t> calls = RunBoot(system, stub, loader);

    CheckBoot(system, calls);
    XSFLIB_CHECK(system.Cpu().Reg(9) == 0x1F && system.Cpu().Reg(10) == 0x2A);
    XSFLIB_CHECK(system.Cpu().Reg(4) == 0x040000D4);
    XSFLIB_CHECK(system.Cpu().Reg(ntdlib::arm::kSp) == gsf::rip::kSystemStack);
}

// The record of a song can have more bytes than a word.
void TestBootStubLongRecord()
{
    const TestLoader loader = MakeLoader(0);
    gsf::rip::BootPlan plan = TestBootPlan();
    plan.continuation = loader.stop;
    plan.hook_word = loader.word;
    plan.songs = {
        {1, 2, 3, 4, 5, 6}, {7, 8, 9, 10, 11, 12}, {13, 14, 15, 16, 17, 18}, {0xAB, 0xCD, 0xEF, 0x12, 0x34, 0x56}};
    plan.song_bytes.insert(plan.song_bytes.end(), {kOtherPatched + 8, kOtherPatched + 9, kOtherPatched + 11});
    const gsf::rip::Stub stub = gsf::rip::BuildBootStub(plan, kStubAddress);
    const TestLoader jumps = MakeLoader(0xE59FF000 | (loader.word - (loader.exit + 8))); // ldr pc, the word
    const agblib::agb::Rom rom = RomWithStub(TestImage(), stub);
    agblib::agb::System system(rom);

    const std::vector<uint32_t> calls = RunBoot(system, stub, jumps);

    CheckBoot(system, calls);
    XSFLIB_CHECK(system.Load(kOtherPatched + 8, 4) == 0x56003412 && system.Load(kOtherPatched + 12, 4) == 0);
    XSFLIB_CHECK(system.Cpu().Reg(9) == 0x1F && system.Cpu().Reg(10) == 0x2A);
}

// Whether BuildBootStub() refuses `plan`.
bool Refused(const gsf::rip::BootPlan& plan)
{
    try
    {
        gsf::rip::BuildBootStub(plan, kStubAddress);
    }
    catch (const std::logic_error&)
    {
        return true;
    }

    return false;
}

// A plan requires one end of its hook, records with a byte for each address and registers from r4 to r11.
void TestBootPlanErrors()
{
    gsf::rip::BootPlan plan = TestBootPlan();
    XSFLIB_CHECK(Refused(plan));
    plan.continuation = kLoader;
    XSFLIB_CHECK(!Refused(plan));
    plan.exit_instruction = 0xE8B58600;
    XSFLIB_CHECK(Refused(plan));
    plan.exit_instruction = 0;

    gsf::rip::BootPlan bytes = plan;
    bytes.song_bytes.push_back(kPatched);
    XSFLIB_CHECK(Refused(bytes));

    for (const int reg : {1, 3, 12, 13})
    {
        gsf::rip::BootPlan registers = plan;
        registers.registers = {{reg, 0}};
        XSFLIB_CHECK(Refused(registers));
    }
}

void TestBranchWord()
{
    XSFLIB_CHECK(gsf::rip::BranchWord(kRomBase, kRomBase + 0xC0) == 0xEA00002E);
    XSFLIB_CHECK(gsf::rip::BranchWord(kRomBase, kRomBase + 0x01FFFF00) == 0xEA7FFFBE);
}

} // namespace

int main()
{
    TestStart();
    TestSongHalfword();
    TestInterruptsAndLoop();
    TestModelRun();
    TestStandIn();
    TestGameHandler();
    TestLaterStart();
    TestOnce();
    TestTimedOperations();
    TestNoTimedOperations();
    TestFade();
    TestFadeErrors();
    TestBootStubExit();
    TestBootStubContinuation();
    TestBootStubLongRecord();
    TestBootPlanErrors();
    TestBranchWord();

    return xsflib::testing::Summary("stub");
}
