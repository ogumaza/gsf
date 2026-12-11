// SPDX-License-Identifier: MIT

#include "rip/stub.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

#include "agblib/agb/rom.h"
#include "agblib/agb/system.h"
#include "ntdlib/arm/assembler.h"
#include "xsflib/bytes.h"

namespace gsf::rip
{

using agblib::agb::kIoBase;
using agblib::agb::kRomBase;
using ntdlib::arm::ArmAssembler;
using ntdlib::arm::Condition;
using ntdlib::arm::kFiqsOff;
using ntdlib::arm::kIrqsOff;
using ntdlib::arm::kLr;
using ntdlib::arm::kModeIrq;
using ntdlib::arm::kModeSupervisor;
using ntdlib::arm::kModeSystem;
using ntdlib::arm::kPc;
using ntdlib::arm::kSp;

namespace
{

// The I/O registers that the stub writes, from the start of the I/O.
constexpr int kDispStat = int(agblib::agb::kRegDispStat - kIoBase);
constexpr int kSoundBias = int(agblib::agb::kRegSoundBias - kIoBase);
constexpr uint32_t kBootSoundBias = 0x0200; // what the BIOS leaves in SOUNDBIAS, by GBATEK
constexpr uint32_t kInterruptBlock = 0x200; // IE, then IF at +2 and IME at +8
constexpr int kIf = 2;
constexpr int kIme = 8;
constexpr uint32_t kVblankIrqEnable = 0x0008; // DISPSTAT's bit

// The BIOS calls that the main loop waits with.
constexpr uint32_t kHalt = 0x02;
constexpr uint32_t kVblankIntrWait = 0x05;

// The BIOS call that unpacks the loader of a game: LZ77UnCompReadNormalWrite8bit.
constexpr uint32_t kLz77UnpackBytes = 0x11;

// The registers of the stub's operations. A call takes its arguments in r0 to r3 and its routine in r12. The stub keeps
// nothing in a register across a call.
constexpr int kR0 = 0;
constexpr int kR1 = 1;
constexpr int kR2 = 2;
constexpr int kR3 = 3;
constexpr int kR12 = 12;

// The registers of the hook of a boot stub.
constexpr int kR9 = 9;
constexpr int kR10 = 10;

constexpr uint16_t Bit(int r)
{
    return uint16_t(1u << r);
}

// rd = the number of the song: the halfword at kSongAddress.
void LoadSong(ArmAssembler& a, int rd)
{
    a.Mov(rd, kSongAddress & 0xFF000000);
    a.Ldrh(rd, rd, int(kSongAddress & 0xFF));
}

// Assembles each of a plan's operations.
class OperationWriter
{
public:
    explicit OperationWriter(ArmAssembler& a) : a_(a)
    {
    }

    void Write(const std::vector<Operation>& operations)
    {
        for (const Operation& operation : operations)
        {
            if (operation.later_start)
            {
                WriteLaterStart(operation);
            }
            else
            {
                Write(operation);
            }
        }
    }

    // Writes the operations of a fade. A value from a table by pass takes the word at the count of passes, which the
    // word at the top of the stack holds.
    void WriteFade(const std::vector<Operation>& operations)
    {
        fade_ = true;
        Write(operations);
        fade_ = false;
    }

    // Writes the power-on word, if an operation tests it. Returns its label, or nothing.
    std::optional<int> WritePowerOnWord()
    {
        if (!power_on_)
        {
            return std::nullopt;
        }

        a_.Bind(*power_on_);
        a_.Word(kPowerOnFirstMusic);
        return power_on_;
    }

    // Writes each table that Write() loaded a value or a routine from, at its label.
    void WriteTables()
    {
        for (const auto& [label, table] : tables_)
        {
            a_.Bind(label);
            for (const uint32_t word : table)
            {
                a_.Word(word);
            }
        }
    }

private:
    // Writes `operation` behind a test of the power-on word: it runs when the word is 0.
    void WriteLaterStart(const Operation& operation)
    {
        if (!power_on_)
        {
            power_on_ = a_.NewLabel();
        }

        const int skip = a_.NewLabel();
        a_.LoadAddress(kR12, *power_on_);
        a_.Ldr(kR12, kR12);
        a_.Sub(kR12, kR12, 0, true);
        a_.B(skip, Condition::kNe);
        Write(operation);
        a_.Bind(skip);
    }

    void Write(const Operation& operation)
    {
        switch (operation.kind)
        {
        case Operation::Kind::kCall:
            {
                if (operation.values.size() > 4)
                {
                    throw std::logic_error("the stub passes up to four arguments");
                }

                for (size_t i = 0; i < operation.values.size(); i++)
                {
                    Load(int(i), operation.values[i]);
                }

                if (!operation.routines.empty())
                {
                    CallFromTable(operation.routines);
                    break;
                }

                a_.LoadConstant(kR12, operation.address);
                if (operation.address & 1)
                {
                    a_.CallThumb(kR12);
                }
                else
                {
                    a_.CallRegister(kR12);
                }
            }
            break;

        case Operation::Kind::kStore:
            {
                Load(kR0, operation.values.at(0));
                a_.LoadConstant(kR1, operation.address);
                if (operation.size == 1)
                {
                    a_.Strb(kR0, kR1);
                }
                else if (operation.size == 2)
                {
                    a_.Strh(kR0, kR1);
                }
                else if (operation.size == 4)
                {
                    a_.Str(kR0, kR1);
                }
                else
                {
                    throw std::logic_error("a store is of 1, 2 or 4 bytes");
                }
            }
            break;

        case Operation::Kind::kCopy:
            Copy(operation);
            break;
        }
    }

    // Calls the Thumb routine of the song from `routines`, or skips the call for an entry of 0. The arguments are in r0
    // to r3 already. The address of the table therefore goes in lr. The call sets lr anyway.
    void CallFromTable(const std::vector<uint32_t>& routines)
    {
        for (const uint32_t routine : routines)
        {
            if (routine != 0 && !(routine & 1))
            {
                throw std::logic_error("a table's routines are Thumb code");
            }
        }

        const int label = a_.NewLabel();
        const int skip = a_.NewLabel();
        tables_.emplace_back(label, routines);
        LoadSong(a_, kR12);
        a_.LoadAddress(kLr, label);
        a_.LdrIndexed(kR12, kLr, kR12, 2);
        a_.Sub(kR12, kR12, 0, true);
        a_.B(skip, Condition::kEq);
        a_.CallThumb(kR12);
        a_.Bind(skip);
    }

    // rd = value. A load from a table uses r12. A call sets r12 to its routine after its arguments.
    void Load(int rd, const Value& value)
    {
        if (!value.by_pass.empty())
        {
            if (!fade_)
            {
                throw std::logic_error("only an operation of a fade takes a value by pass");
            }

            const int label = a_.NewLabel();
            tables_.emplace_back(label, value.by_pass);
            a_.Ldr(kR12, kSp);
            a_.LoadAddress(rd, label);
            a_.LdrIndexed(rd, rd, kR12, 2);
            return;
        }

        if (!value.table.empty())
        {
            const int label = a_.NewLabel();
            tables_.emplace_back(label, value.table);
            LoadSong(a_, kR12);
            a_.LoadAddress(rd, label);
            a_.LdrIndexed(rd, rd, kR12, 2);
            return;
        }

        if (!value.song)
        {
            a_.LoadConstant(rd, value.constant);
            return;
        }

        LoadSong(a_, rd);
        if (value.constant != 0)
        {
            a_.Add(rd, rd, value.constant);
        }
    }

    // A loop of words where the size is a multiple of 4, or else of bytes.
    void Copy(const Operation& operation)
    {
        if (operation.size == 0)
        {
            return;
        }

        const bool words = operation.size % 4 == 0 && operation.address % 4 == 0 && operation.destination % 4 == 0;
        a_.LoadConstant(kR0, operation.address);
        a_.LoadConstant(kR1, operation.destination);
        a_.LoadConstant(kR2, words ? operation.size / 4 : operation.size);

        const int loop = a_.NewLabel();
        a_.Bind(loop);
        if (words)
        {
            a_.LdrPost(kR3, kR0, 4);
            a_.StrPost(kR3, kR1, 4);
        }
        else
        {
            a_.LdrbPost(kR3, kR0, 1);
            a_.StrbPost(kR3, kR1, 1);
        }
        a_.Sub(kR2, kR2, 1, true);
        a_.B(loop, Condition::kNe);
    }

    ArmAssembler& a_;
    std::vector<std::pair<int, std::vector<uint32_t>>> tables_;
    std::optional<int> power_on_; // the label of the power-on word, once an operation tests it
    bool fade_ = false;           // whether the operations written are a fade's
};

// The interrupt handler that the BIOS calls in IRQ mode, with r0 to r3, r12 and lr saved. It acknowledges the
// interrupts that are on and have come, in IF and in the BIOS flags. It then runs their operations in system mode, with
// IRQs still off, on the stack of the code that the interrupt stopped.
void WriteInterruptHandler(ArmAssembler& a, OperationWriter& writer, const StubPlan& plan)
{
    a.Mov(kR12, kIoBase);
    a.Add(kR12, kR12, kInterruptBlock);
    a.Ldr(kR0, kR12);
    a.AndShifted(kR0, kR0, kR0, 16);
    a.Strh(kR0, kR12, kIf);
    a.LoadConstant(kR1, kBiosIrqFlags);
    a.Ldrh(kR2, kR1);
    a.OrrRegister(kR2, kR2, kR0);
    a.Strh(kR2, kR1);

    a.SetControl(kModeSystem | kIrqsOff | kFiqsOff);
    a.Push(Bit(kR0) | Bit(kLr));
    for (const InterruptHandler& handler : plan.handlers)
    {
        const int next = a.NewLabel();
        a.Ldr(kR0, kSp);
        a.Tst(kR0, handler.interrupt);
        a.B(next, Condition::kEq);
        writer.Write(handler.operations);
        a.Bind(next);
    }
    a.Pop(Bit(kR0) | Bit(kLr));
    a.SetControl(kModeIrq | kIrqsOff | kFiqsOff);
    a.Bx(kLr);
}

// Throws std::logic_error for a plan that a boot stub can't follow.
void CheckBootPlan(const BootPlan& plan)
{
    if ((plan.exit_instruction == 0) == (plan.continuation == 0))
    {
        throw std::logic_error("a hook ends with an instruction or with a jump");
    }

    for (const std::vector<uint8_t>& record : plan.songs)
    {
        if (record.size() != plan.song_bytes.size())
        {
            throw std::logic_error("the record of a song has a byte for each address");
        }
    }

    for (const RegisterValue& value : plan.registers)
    {
        if (value.reg < kFirstPlanRegister || value.reg > kLastPlanRegister)
        {
            throw std::logic_error("a boot plan sets registers from r4 to r11");
        }
    }
}

// The bytes of a song's record in one word of the stub.
constexpr size_t kRecordWord = sizeof(uint32_t);

// The hook of a boot stub. It writes with r9 and r10 alone, and changes no flag. `tables` are the labels of the tables
// of the songs' records, one for each word of a record.
void WriteHook(ArmAssembler& a, const BootPlan& plan, std::span<const int> tables)
{
    const bool jumps = plan.continuation != 0;
    if (jumps)
    {
        a.Push(Bit(kR9) | Bit(kR10));
    }

    for (const MemoryPatch& patch : plan.patches)
    {
        a.LoadConstant(kR9, patch.address);
        for (const uint8_t byte : patch.bytes)
        {
            a.Mov(kR10, byte);
            a.StrbPost(kR10, kR9, 1);
        }
    }

    for (size_t i = 0; i < plan.song_bytes.size(); i++)
    {
        if (i % kRecordWord == 0)
        {
            LoadSong(a, kR10);
            a.LoadAddress(kR9, tables[i / kRecordWord]);
            a.LdrIndexed(kR10, kR9, kR10, 2);
        }
        else
        {
            // The assembler shifts only inside an AND: an AND with every bit set gives the shifted word.
            a.LoadConstant(kR9, 0xFFFFFFFF);
            a.AndShifted(kR10, kR9, kR10, 8);
        }

        a.LoadConstant(kR9, plan.song_bytes[i]);
        a.Strb(kR10, kR9);
    }

    if (jumps)
    {
        a.Pop(Bit(kR9) | Bit(kR10));
        a.LoadConstant(kPc, plan.continuation);
    }
    else
    {
        a.Word(plan.exit_instruction);
    }
}

} // namespace

bool HasTimedOperations(const StubPlan& plan)
{
    return plan.timed.passes != 0 && !plan.timed.operations.empty();
}

uint32_t FadePasses(const StubPlan& plan)
{
    if (plan.fade.empty())
    {
        return 0;
    }

    size_t passes = 0;
    for (const Operation& operation : plan.fade)
    {
        for (const Value& value : operation.values)
        {
            if (value.by_pass.empty())
            {
                continue;
            }

            if (passes != 0 && value.by_pass.size() != passes)
            {
                throw std::logic_error("the tables by pass of a fade have one length");
            }

            passes = value.by_pass.size();
        }
    }

    return uint32_t(std::max<size_t>(passes, 1));
}

Value SongTable(std::vector<uint32_t> table)
{
    Value value;
    value.table = std::move(table);
    return value;
}

Value PassTable(std::vector<uint32_t> table)
{
    Value value;
    value.by_pass = std::move(table);
    return value;
}

std::vector<Value> Constants(std::span<const uint32_t> words)
{
    std::vector<Value> values;
    values.reserve(words.size());
    for (const uint32_t word : words)
    {
        values.push_back({word});
    }

    return values;
}

Operation Operation::Call(uint32_t routine, std::vector<Value> args)
{
    Operation o;
    o.kind = Kind::kCall;
    o.address = routine;
    o.values = std::move(args);
    return o;
}

Operation Operation::CallFromTable(std::vector<uint32_t> routines, std::vector<Value> args)
{
    Operation o = Call(0, std::move(args));
    o.routines = std::move(routines);
    return o;
}

Operation Operation::Store(uint32_t address, Value value, int size)
{
    Operation o;
    o.kind = Kind::kStore;
    o.address = address;
    o.size = uint32_t(size);
    o.values = {value};
    return o;
}

Operation Operation::Copy(uint32_t source, uint32_t destination, uint32_t size)
{
    Operation o;
    o.kind = Kind::kCopy;
    o.address = source;
    o.destination = destination;
    o.size = size;
    return o;
}

uint32_t StubSize(const StubPlan& plan)
{
    // The size doesn't depend on the address: the literal pool keeps the address of each label apart from the
    // constants, even where the two have the same value.
    return uint32_t(BuildStub(plan, kRomBase).code.size());
}

Stub BuildStub(const StubPlan& plan, uint32_t address)
{
    ArmAssembler a(address);
    const int interrupt_handler = a.NewLabel();
    const int loop = a.NewLabel();
    OperationWriter writer(a);

    // The stacks of the modes that the stub runs in, with the IRQs and the FIQs off.
    a.SetControl(kModeIrq | kIrqsOff | kFiqsOff);
    a.LoadConstant(kSp, kIrqStack);
    a.SetControl(kModeSupervisor | kIrqsOff | kFiqsOff);
    a.LoadConstant(kSp, kSupervisorStack);
    a.SetControl(kModeSystem | kIrqsOff | kFiqsOff);
    a.LoadConstant(kSp, kSystemStack);

    // SOUNDBIAS as the BIOS leaves it, IME off, and the handler in place: that of the stub, or that of the game.
    a.Mov(kR0, kIoBase);
    a.LoadConstant(kR1, kBootSoundBias);
    a.Strh(kR1, kR0, kSoundBias);
    a.Add(kR0, kR0, kInterruptBlock);
    a.Mov(kR1, 0);
    a.Strh(kR1, kR0, kIme);
    if (plan.game_handler != 0)
    {
        a.LoadConstant(kR0, plan.game_handler);
    }
    else
    {
        a.LoadAddress(kR0, interrupt_handler);
    }
    a.LoadConstant(kR1, kIrqHandler);
    a.Str(kR0, kR1);

    // The game's set-up and the song's start.
    writer.Write(plan.start);

    // The interrupts on: the bit of the vertical blank in DISPSTAT, each interrupt in IE, then IME and the CPSR.
    a.Mov(kR2, kIoBase);
    if (plan.interrupts & kIrqVblank)
    {
        a.Ldrh(kR0, kR2, kDispStat);
        a.Orr(kR0, kR0, kVblankIrqEnable);
        a.Strh(kR0, kR2, kDispStat);
    }
    a.Add(kR2, kR2, kInterruptBlock);
    a.Ldrh(kR0, kR2);
    a.LoadConstant(kR1, plan.interrupts);
    a.OrrRegister(kR0, kR0, kR1);
    a.Strh(kR0, kR2);
    a.Mov(kR0, 1);
    a.Strh(kR0, kR2, kIme);
    a.SetControl(kModeSystem);
    writer.Write(plan.once);

    // The words of the main loop on the stack: the passes that are left before the timed operations, then the count of
    // passes of the fade on top.
    const bool timed = HasTimedOperations(plan);
    if (timed)
    {
        a.LoadConstant(kR0, plan.timed.passes);
        a.Push(Bit(kR0));
    }

    const uint32_t fade_passes = FadePasses(plan);
    const int timed_word = fade_passes != 0 ? 4 : 0;
    if (fade_passes != 0)
    {
        a.Mov(kR0, 0);
        a.Push(Bit(kR0));
    }

    // The main loop: a wait for the next vertical blank, or for any interrupt without one, then the frame's work.
    a.Bind(loop);
    a.Swi(plan.interrupts & kIrqVblank ? kVblankIntrWait : kHalt);
    if (fade_passes != 0)
    {
        // The fade runs while its count of passes is under its passes, and the count then stays there.
        const int faded = a.NewLabel();
        a.Ldr(kR0, kSp);
        a.LoadConstant(kR1, fade_passes);
        a.CmpRegister(kR0, kR1);
        a.B(faded, Condition::kCs);
        writer.WriteFade(plan.fade);
        a.Ldr(kR0, kSp);
        a.Add(kR0, kR0, 1);
        a.Str(kR0, kSp);
        a.Bind(faded);
    }

    writer.Write(plan.frame);
    if (timed)
    {
        // The passes that are left. The pass that takes the last one runs the operations, and the word then stays 0.
        a.Ldr(kR0, kSp, timed_word);
        a.Sub(kR0, kR0, 0, true);
        a.B(loop, Condition::kEq);
        a.Sub(kR0, kR0, 1, true);
        a.Str(kR0, kSp, timed_word);
        a.B(loop, Condition::kNe);
        writer.Write(plan.timed.operations);
    }
    a.B(loop);

    if (plan.game_handler == 0)
    {
        a.Bind(interrupt_handler);
        WriteInterruptHandler(a, writer, plan);
    }

    // The literal pool, the power-on word, then the tables. A table can be larger than the reach of a load.
    a.Pool();
    const std::optional<int> power_on = writer.WritePowerOnWord();
    writer.WriteTables();

    Stub stub;
    stub.address = address;
    stub.loop = a.Address(loop);
    stub.power_on = power_on ? a.Address(*power_on) : 0;
    stub.code = a.Finish();
    return stub;
}

Stub BuildBootStub(const BootPlan& plan, uint32_t address)
{
    CheckBootPlan(plan);
    ArmAssembler a(address);
    const int hook = a.NewLabel();

    // The tables of the songs' records, one for each word of a record. The bytes past a record's end are 0.
    std::vector<int> tables((plan.song_bytes.size() + kRecordWord - 1) / kRecordWord);
    for (int& table : tables)
    {
        table = a.NewLabel();
    }

    // The stacks of the modes, with the interrupts on in the CPSR, as the entry code of the game leaves them.
    static constexpr std::pair<uint32_t, uint32_t> kStacks[] = {
        {kModeIrq, kIrqStack}, {kModeSupervisor, kSupervisorStack}, {kModeSystem, kSystemStack}};
    for (const auto& [mode, stack] : kStacks)
    {
        a.SetControl(mode);
        a.LoadConstant(kSp, stack);
    }

    // The loader, with the words replaced in it. The BIOS call changes r0 and r1.
    a.LoadConstant(kR0, plan.loader_source);
    a.LoadConstant(kR1, plan.loader);
    a.Push(Bit(kR0) | Bit(kR1));
    a.Swi(kLz77UnpackBytes);
    a.Pop(Bit(kR0) | Bit(kR1));
    for (const auto& [word, value] : plan.loader_words)
    {
        a.LoadConstant(kR2, word);
        a.LoadConstant(kR3, value);
        a.Str(kR3, kR2);
    }
    a.LoadConstant(kR2, plan.hook_word);
    a.LoadAddress(kR3, hook);
    a.Str(kR3, kR2);

    for (const RegisterValue& value : plan.registers)
    {
        a.LoadConstant(value.reg, value.value);
    }
    a.Bx(kR1);

    a.Bind(hook);
    WriteHook(a, plan, tables);

    a.Pool();
    for (size_t word = 0; word < tables.size(); word++)
    {
        a.Bind(tables[word]);
        for (std::vector<uint8_t> record : plan.songs)
        {
            record.resize(kRecordWord * tables.size());
            a.Word(xsflib::LoadLe32(&record[kRecordWord * word]));
        }
    }

    Stub stub;
    stub.address = address;
    stub.code = a.Finish();
    return stub;
}

uint32_t BranchWord(uint32_t from, uint32_t to)
{
    const int64_t offset = (int64_t(to) - (int64_t(from) + 8)) / 4;
    if ((to - from) % 4 != 0 || offset < -0x800000 || offset > 0x7FFFFF)
    {
        throw std::logic_error("the stub lies out of the first word's reach");
    }

    return 0xEA000000 | (uint32_t(offset) & 0xFFFFFF);
}

} // namespace gsf::rip
