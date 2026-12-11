// SPDX-License-Identifier: MIT

// The stub of a set: the ARM code that replaces the start-up code of the game. The first word of the cartridge branches
// to it. The stub sets up the stacks and the interrupt handler. It makes the calls of the start-up code that set up the
// sound driver, and starts the song whose number the mini stores. It then runs the driver as the game does: the
// routines that the interrupt handler of the game calls, any routine that the game runs once with the interrupts on,
// and those that the main loop calls after each vertical blank. In the first passes of the main loop, it can make the
// steps of a fade that the game makes after the start. After a number of passes, it can make other calls once, such as
// the stop of a song.
//
// A game that the stub only boots gets a second kind of stub (BootPlan). It does the work of the entry code of the
// game, and puts a hook in the loader that the game unpacks. The game then runs by itself.
//
// The code of the stub follows the ARM Architecture Reference Manual and the description of the GBA BIOS in GBATEK. The
// BIOS calls the interrupt handler of the stub through the word at 0x03007FFC. The handler acknowledges each interrupt
// in IF and in the BIOS flags at 0x03007FF8. VBlankIntrWait waits on those flags.

#pragma once

#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace gsf::rip
{

// The bits of IE and IF of the interrupts that the drivers use.
constexpr uint16_t kIrqVblank = 0x0001;
constexpr uint16_t kIrqVcount = 0x0004;
constexpr uint16_t kIrqTimer1 = 0x0010;
constexpr uint16_t kIrqDma1 = 0x0200;
constexpr uint16_t kIrqDma2 = 0x0400;

// The stacks that the BIOS gives each mode, by GBATEK.
constexpr uint32_t kIrqStack = 0x03007FA0;
constexpr uint32_t kSupervisorStack = 0x03007FE0;
constexpr uint32_t kSystemStack = 0x03007F00;

// The words of the BIOS in the work memory: the flags that IntrWait waits on, and the address of the interrupt handler.
constexpr uint32_t kBiosIrqFlags = 0x03007FF8;
constexpr uint32_t kIrqHandler = 0x03007FFC;

// Where a mini stores the number of the song for the stub to read: the last two bytes of the cartridge header. They're
// reserved, and outside the complement check of the header (GBATEK, "Cartridge Header"). The high byte of the address
// is that of the entry point, as the GSF description asks, whatever the size of the image. The number has 16 bits.
constexpr uint32_t kSongAddress = 0x080000BE;
constexpr uint32_t kMaxSong = 0xFFFF;

// A value that the stub passes to a routine or stores: a constant, plus the number of the song when `song` is set. With
// a table, the value is the word of the table at the number of the song instead. With a table by pass, which only an
// operation of StubPlan::fade takes, it's the word of that table at the pass of the main loop, counted from 0. The
// stub places the tables after its literal pool.
struct Value
{
    uint32_t constant = 0;
    bool song = false;
    std::vector<uint32_t> table = {};
    std::vector<uint32_t> by_pass = {};
};

// The value that `table` contains for the song.
Value SongTable(std::vector<uint32_t> table);

// The value that `table` contains for the pass of the main loop.
Value PassTable(std::vector<uint32_t> table);

// A constant value for each of `words`, in order.
std::vector<Value> Constants(std::span<const uint32_t> words);

// One thing that the stub does: a call of a routine (Thumb when bit 0 of its address is set) with up to four arguments,
// a store of 1, 2 or 4 bytes, or a copy of `size` bytes. A call can take its routine from a table indexed by the song's
// number. Its routines are then Thumb code, and an entry of 0 skips the call.
//
// An operation with `later_start` runs only at a start after the game's first music since power-on. The stub then
// tests its power-on word (Stub::power_on) first, and runs the operation when the word is 0. The word is 1 as ripped. A
// player writes 0 to it before the boot for a later start (xsflib/player/power_on.h).
struct Operation
{
    enum class Kind
    {
        kCall,
        kStore,
        kCopy,
    };

    static Operation Call(uint32_t routine, std::vector<Value> args = {});
    static Operation CallFromTable(std::vector<uint32_t> routines, std::vector<Value> args = {});
    static Operation Store(uint32_t address, Value value, int size);
    static Operation Copy(uint32_t source, uint32_t destination, uint32_t size);

    Kind kind = Kind::kCall;
    uint32_t address = 0; // the routine, the store's address or the copy's source
    uint32_t destination = 0;
    uint32_t size = 0;
    std::vector<Value> values;      // a call's arguments, or a store's value
    std::vector<uint32_t> routines; // a call's routine for each song, in place of `address`
    bool later_start = false;
};

// What the stub runs for an interrupt. The model of the console has no interrupts. Each frame, the model runs the
// handlers in the order of StubPlan::handlers: a handler of the vertical blank once, and any other `per_frame` times on
// average.
struct InterruptHandler
{
    uint16_t interrupt = kIrqVblank; // one bit
    std::vector<Operation> operations;
    double per_frame = 1.0;
};

// What the main loop runs once, at the end of one of its passes: the stop of a song that the game's code stops after a
// time.
struct TimedOperations
{
    uint32_t passes = 0; // the pass, counted from 1. 0 runs nothing
    std::vector<Operation> operations;
};

// What a driver's stub does, in the game's order.
struct StubPlan
{
    // Before the interrupts are on: the game's set-up of the driver, then the start of the song.
    std::vector<Operation> start;

    // The interrupts that the stub turns on in IE, besides any that `start` turned on. The interrupt of the vertical
    // blank also requires its bit in DISPSTAT. The stub sets that bit.
    uint16_t interrupts = kIrqVblank;

    // What the interrupt handler runs, for each interrupt, in this order.
    std::vector<InterruptHandler> handlers;

    // What the stub runs once with the interrupts on, before the main loop: a routine of the game that returns only
    // when its sound ends, such as the play of a movie, which waits on what its interrupts do.
    std::vector<Operation> once;

    // What the main loop runs after each vertical blank in its first passes, before `frame`: the steps of a fade that
    // the game makes after the start, such as a rise of the music's volume. Its values can come from tables by pass
    // (Value::by_pass), all of one length. It runs in as many passes as those tables have words, or in one without
    // one.
    std::vector<Operation> fade;

    // What the main loop runs after each vertical blank.
    std::vector<Operation> frame;

    // What the main loop runs once, after `frame`. The stub counts the passes in a word on its stack.
    TimedOperations timed;

    // The interrupt handler of the game, or 0 for the handler of the stub. With a handler of the game, the stub stores
    // it at kIrqHandler in place of the stub handler. `start` then sets up what the handler of the game calls.
    // `handlers` then serves only the model: what each interrupt runs. A driver requires the handler of the game when
    // its interrupt routine returns through registers that only that handler sets, and turns the interrupts on again
    // inside.
    uint32_t game_handler = 0;
};

// The value that a register has when the stub jumps to the code of the game.
struct RegisterValue
{
    int reg = 0;
    uint32_t value = 0;
};

// Bytes that go to `address` in the work memory.
struct MemoryPatch
{
    uint32_t address = 0;
    std::vector<uint8_t> bytes;
};

// The registers that a boot plan sets.
constexpr int kFirstPlanRegister = 4;
constexpr int kLastPlanRegister = 11;

// What a stub that boots a game does. The stub sets up the stacks with the interrupts on, as the entry code of the game
// does. It unpacks the loader of the game, replaces words of the loader, sets the registers and jumps to the loader.
// The loader reaches the hook of the stub one or more times. Each time, the hook writes the patches, then the bytes of
// the song, and goes back to the code of the game. It keeps every register and the flags, except those that
// `exit_instruction` loads.
struct BootPlan
{
    // The loader, packed for the BIOS call LZ77UnCompReadNormalWrite8bit, and the address that it's unpacked to and
    // that the stub jumps to, in ARM state. r0 and r1 then have these two values.
    uint32_t loader_source = 0;
    uint32_t loader = 0;

    // The registers at the jump, from kFirstPlanRegister to kLastPlanRegister.
    std::vector<RegisterValue> registers;

    // The words of the unpacked loader that the stub replaces, and the word that gets the address of the hook.
    std::vector<std::pair<uint32_t, uint32_t>> loader_words;
    uint32_t hook_word = 0;

    // The end of the hook, one of the two. `exit_instruction` is the instruction of the loader that the replaced words
    // take the place of. It loads r9, r10 and the pc, and the hook uses r9 and r10. With `continuation`, the hook saves
    // r9 and r10 on the stack, and jumps to that address in ARM state.
    uint32_t exit_instruction = 0;
    uint32_t continuation = 0;

    // What the hook writes: the patches, then each byte of the song's record in `songs` at the address in `song_bytes`.
    // Every record has as many bytes as `song_bytes` has addresses.
    std::vector<MemoryPatch> patches;
    std::vector<std::vector<uint8_t>> songs;
    std::vector<uint32_t> song_bytes;
};

// A stub assembled at its address. A stub with an operation marked `later_start` has a power-on word after its literal
// pool, before its tables.
struct Stub
{
    uint32_t address = 0;  // the first instruction of the stub: the target of the first word of the cartridge
    uint32_t loop = 0;     // the first instruction of the main loop, the wait for the next interrupt, or 0 without one
    uint32_t power_on = 0; // the address of the power-on word, or 0 for a stub without one
    std::vector<uint8_t> code;
};

// The value of the power-on word as ripped: a start of the game's first music.
constexpr uint32_t kPowerOnFirstMusic = 1;

// Whether `plan` has timed operations to run.
bool HasTimedOperations(const StubPlan& plan);

// The passes of the main loop that run the fade of `plan`, or 0 without one. Throws std::logic_error where two of its
// tables by pass differ in length.
uint32_t FadePasses(const StubPlan& plan);

// The bytes of the stub for `plan`: the room to find for it.
uint32_t StubSize(const StubPlan& plan);

// Assembles `plan` at `address`, a multiple of 4. The stub reads the song's number at kSongAddress.
Stub BuildStub(const StubPlan& plan, uint32_t address);

// Assembles the stub for `plan` at `address`, a multiple of 4. The stub has no main loop. It reads the song's number at
// kSongAddress. Its size is the same at every address. Throws std::logic_error for a plan that a stub can't follow.
Stub BuildBootStub(const BootPlan& plan, uint32_t address);

// The ARM branch in the first word of the cartridge: from `from` to `to`.
uint32_t BranchWord(uint32_t from, uint32_t to);

} // namespace gsf::rip
