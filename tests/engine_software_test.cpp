// SPDX-License-Identifier: MIT

// Tests of the stub's operations for the steps of the game's code that agblib gives for Engine Software's driver: the
// set-up's calls and stores, and the songs' starts merged into calls and stores from tables by song.

#include "rip/drivers/engine_software.h"

#include <cstdint>
#include <stdexcept>
#include <vector>

#include "agblib/engine_software/driver.h"
#include "xsflib/testing/check.h"

#include "rip/stub.h"

namespace
{

using agblib::engine_software::GameStep;
using gsf::rip::Operation;

constexpr uint32_t kStart = 0x08000101;
constexpr uint32_t kVolume = 0x08000201;
constexpr uint32_t kJingle = 0x08000301;
constexpr uint32_t kRamp = 0x08000401;
constexpr uint32_t kVcount = 0x08000501;
constexpr uint32_t kObject = 0x02000000;
constexpr uint32_t kCentre = 0x030003DC;

// A store and a call keep their kinds, addresses and values.
void TestStepOperations()
{
    const std::vector<GameStep> steps = {{.address = kObject, .values = {4}, .size = 4},
                                         {.address = kStart, .values = {kObject, 9}}};

    const std::vector<Operation> operations = gsf::rip::StepOperations(steps);

    XSFLIB_CHECK(operations.size() == 2);
    XSFLIB_CHECK(operations[0].kind == Operation::Kind::kStore && operations[0].address == kObject &&
                 operations[0].size == 4 && operations[0].values.at(0).constant == 4);
    XSFLIB_CHECK(operations[1].kind == Operation::Kind::kCall && operations[1].address == kStart &&
                 operations[1].routines.empty() && operations[1].values.size() == 2 &&
                 operations[1].values[1].constant == 9);
}

// Three songs: a start, a jingle of two calls and another start. The first place calls each song's first routine with
// its arguments from tables. The second calls only the jingle's routine, and the other songs skip it.
void TestSongStartOperations()
{
    const std::vector<std::vector<GameStep>> starts = {
        {{.address = kStart, .values = {kObject, 0, 0x40, 0xD2}}},
        {{.address = kVolume, .values = {0xD2}}, {.address = kJingle, .values = {kObject, 1}}},
        {{.address = kStart, .values = {kObject, 2, 1, 0xD2}}},
    };

    const std::vector<Operation> operations = gsf::rip::SongStartOperations(starts);

    XSFLIB_CHECK(operations.size() == 2);
    XSFLIB_CHECK(operations[0].routines == (std::vector<uint32_t>{kStart, kVolume, kStart}));
    XSFLIB_CHECK(operations[0].values.size() == 4);
    XSFLIB_CHECK(operations[0].values[0].table == (std::vector<uint32_t>{kObject, 0xD2, kObject}));
    XSFLIB_CHECK(operations[0].values[2].table == (std::vector<uint32_t>{0x40, 0, 1}));
    XSFLIB_CHECK(operations[1].routines == (std::vector<uint32_t>{0, kJingle, 0}));
    XSFLIB_CHECK(operations[1].values.size() == 2);
    XSFLIB_CHECK(operations[1].values[1].table == (std::vector<uint32_t>{0, 1, 0}));
}

// A start that ends with the manager's step of the ramp, a jingle and a plain start. The second place calls the step
// with one argument and the jingle with two: its tables have the jingle's song, and 0 for the step and the plain start.
void TestSongStartWithStep()
{
    const std::vector<std::vector<GameStep>> starts = {
        {{.address = kStart, .values = {kObject, 0, 0x40, 0xD2}}, {.address = kRamp, .values = {kObject}}},
        {{.address = kVolume, .values = {0xD2}}, {.address = kJingle, .values = {kObject, 1}}},
        {{.address = kStart, .values = {kObject, 2, 0x40, 0xD2}}},
    };

    const std::vector<Operation> operations = gsf::rip::SongStartOperations(starts);

    XSFLIB_CHECK(operations.size() == 2);
    XSFLIB_CHECK(operations[1].routines == (std::vector<uint32_t>{kRamp, kJingle, 0}));
    XSFLIB_CHECK(operations[1].values.size() == 2);
    XSFLIB_CHECK(operations[1].values[0].table == (std::vector<uint32_t>{kObject, kObject, 0}));
    XSFLIB_CHECK(operations[1].values[1].table == (std::vector<uint32_t>{0, 1, 0}));
}

// Every start begins with a store of the clip table's centre at one address, and one start then calls the manager's
// routine of the vertical count before its start. The first place is a store with its value from a table by song.
void TestSongStartWithStore()
{
    const std::vector<std::vector<GameStep>> starts = {
        {{.address = kCentre, .values = {0x03004338}, .size = 4},
         {.address = kVcount, .values = {kObject}},
         {.address = kStart, .values = {kObject, 0, 0x40, 0xD2}}},
        {{.address = kCentre, .values = {0x03004238}, .size = 4}, {.address = kStart, .values = {kObject, 1, 1, 0xD2}}},
    };

    const std::vector<Operation> operations = gsf::rip::SongStartOperations(starts);

    XSFLIB_CHECK(operations.size() == 3);
    XSFLIB_CHECK(operations[0].kind == Operation::Kind::kStore && operations[0].address == kCentre &&
                 operations[0].size == 4 && operations[0].values.size() == 1);
    XSFLIB_CHECK(operations[0].values[0].table == (std::vector<uint32_t>{0x03004338, 0x03004238}));
    XSFLIB_CHECK(operations[1].kind == Operation::Kind::kCall);
    XSFLIB_CHECK(operations[1].routines == (std::vector<uint32_t>{kVcount, kStart}));
    XSFLIB_CHECK(operations[2].routines == (std::vector<uint32_t>{kStart, 0}));
}

// A store that every start makes marked GameStep::later_start keeps the mark, and so does a step's operation. A store
// marked in only some starts, and a marked call, have no form in the stub.
void TestLaterStartStore()
{
    const std::vector<std::vector<GameStep>> starts = {
        {{.address = kCentre, .values = {0x03004338}, .size = 4},
         {.address = 0x03004338, .values = {0}, .size = 1, .later_start = true},
         {.address = kStart, .values = {kObject, 0, 0x40, 0xD2}}},
        {{.address = kCentre, .values = {0x03004238}, .size = 4},
         {.address = 0x03004338, .values = {0}, .size = 1, .later_start = true},
         {.address = kStart, .values = {kObject, 1, 1, 0xD2}}},
    };
    const std::vector<GameStep> steps = {{.address = kCentre, .values = {0}, .size = 1, .later_start = true}};
    std::vector<std::vector<GameStep>> uneven = starts;
    uneven[1][1].later_start = false;
    std::vector<std::vector<GameStep>> marked_call = starts;
    marked_call[0][2].later_start = true;

    const std::vector<Operation> operations = gsf::rip::SongStartOperations(starts);
    const std::vector<Operation> step_operations = gsf::rip::StepOperations(steps);
    int threw = 0;
    for (const std::vector<std::vector<GameStep>>* bad : {&uneven, &marked_call})
    {
        try
        {
            gsf::rip::SongStartOperations(*bad);
        }
        catch (const std::logic_error&)
        {
            threw++;
        }
    }

    XSFLIB_CHECK(operations.size() == 3);
    XSFLIB_CHECK(!operations[0].later_start);
    XSFLIB_CHECK(operations[1].kind == Operation::Kind::kStore && operations[1].later_start);
    XSFLIB_CHECK(operations[1].size == 1 && operations[1].values[0].table == (std::vector<uint32_t>{0, 0}));
    XSFLIB_CHECK(!operations[2].later_start);
    XSFLIB_CHECK(step_operations.size() == 1 && step_operations[0].later_start);
    XSFLIB_CHECK(threw == 2);
}

// A store that only some starts make at a place, or at another address, has no form in the stub.
void TestStartWithUnevenStore()
{
    const std::vector<std::vector<std::vector<GameStep>>> cases = {
        {{{.address = kCentre, .values = {1}, .size = 4}}, {{.address = kStart, .values = {kObject, 1, 1, 0xD2}}}},
        {{{.address = kCentre, .values = {1}, .size = 4}}, {{.address = kObject, .values = {1}, .size = 4}}},
        {{{.address = kStart, .values = {kObject, 1, 1, 0xD2}}}, {{.address = kCentre, .values = {1}, .size = 4}}},
    };

    int threw = 0;
    for (const std::vector<std::vector<GameStep>>& starts : cases)
    {
        try
        {
            gsf::rip::SongStartOperations(starts);
        }
        catch (const std::logic_error&)
        {
            threw++;
        }
    }

    XSFLIB_CHECK(threw == 3);
}

} // namespace

int main()
{
    TestStepOperations();
    TestSongStartOperations();
    TestSongStartWithStep();
    TestSongStartWithStore();
    TestStartWithUnevenStore();
    TestLaterStartStore();

    return xsflib::testing::Summary("engine_software");
}
