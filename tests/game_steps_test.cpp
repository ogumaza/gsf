// SPDX-License-Identifier: MIT

// Tests of the stub's operations for the steps of the game's code that agblib gives for a driver: the set-up's calls
// and stores, the songs' starts merged into calls and stores from tables by song, and a start that every song shares.

#include "rip/game_steps.h"

#include <cstdint>
#include <stdexcept>
#include <vector>

#include "agblib/agb/game_steps.h"
#include "xsflib/testing/check.h"

#include "rip/stub.h"

namespace
{

using agblib::agb::GameStep;
using gsf::rip::Operation;

constexpr uint32_t kStart = 0x08000101;
constexpr uint32_t kVolume = 0x08000201;
constexpr uint32_t kJingle = 0x08000301;
constexpr uint32_t kRamp = 0x08000401;
constexpr uint32_t kVcount = 0x08000501;
constexpr uint32_t kObject = 0x02000000;
constexpr uint32_t kCentre = 0x030003DC;

using Starts = std::vector<std::vector<GameStep>>;

// Returns how many of `cases` `convert` refuses with std::logic_error.
template <typename Convert>
int Refusals(const std::vector<Starts>& cases, const Convert& convert)
{
    int threw = 0;
    for (const Starts& starts : cases)
    {
        try
        {
            convert(starts);
        }
        catch (const std::logic_error&)
        {
            threw++;
        }
    }

    return threw;
}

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
    const int threw = Refusals({uneven, marked_call}, gsf::rip::SongStartOperations);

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

    const int threw = Refusals(cases, gsf::rip::SongStartOperations);

    XSFLIB_CHECK(threw == 3);
}

// Two songs that make the same two steps: a store of a constant, then a call with the song's header and a constant
// volume. The marked value comes from a table by song, and the others stay constants.
void TestSharedStartValues()
{
    const std::vector<std::vector<GameStep>> starts = {
        {{.address = kCentre, .values = {7}, .size = 1, .later_start = true},
         {.address = kStart, .values = {kObject, 0x08040000, 4}, .song_values = 0b10}},
        {{.address = kCentre, .values = {7}, .size = 1, .later_start = true},
         {.address = kStart, .values = {kObject, 0x08050000, 4}, .song_values = 0b10}},
    };

    const std::vector<Operation> operations = gsf::rip::SharedStartOperations(starts);

    XSFLIB_CHECK(operations.size() == 2);
    XSFLIB_CHECK(operations[0].kind == Operation::Kind::kStore && operations[0].address == kCentre &&
                 operations[0].size == 1 && operations[0].later_start);
    XSFLIB_CHECK(operations[0].values.size() == 1 && operations[0].values[0].constant == 7 &&
                 operations[0].values[0].table.empty());
    XSFLIB_CHECK(operations[1].kind == Operation::Kind::kCall && operations[1].address == kStart &&
                 operations[1].routines.empty() && !operations[1].later_start);
    XSFLIB_CHECK(operations[1].values.size() == 3);
    XSFLIB_CHECK(operations[1].values[0].constant == kObject && operations[1].values[0].table.empty());
    XSFLIB_CHECK(operations[1].values[1].table == (std::vector<uint32_t>{0x08040000, 0x08050000}));
    XSFLIB_CHECK(operations[1].values[2].constant == 4 && operations[1].values[2].table.empty());
}

// A marked store takes its value from a table by song too.
void TestSharedStartStore()
{
    const std::vector<std::vector<GameStep>> starts = {
        {{.address = kCentre, .values = {0x03004338}, .size = 4, .song_values = 0b1}},
        {{.address = kCentre, .values = {0x03004238}, .size = 4, .song_values = 0b1}},
    };

    const std::vector<Operation> operations = gsf::rip::SharedStartOperations(starts);

    XSFLIB_CHECK(operations.size() == 1 && operations[0].kind == Operation::Kind::kStore);
    XSFLIB_CHECK(operations[0].values.at(0).table == (std::vector<uint32_t>{0x03004338, 0x03004238}));
}

// No songs, and each way in which a song's steps can differ from the first song's, have no form in a shared start.
void TestSharedStartRefusals()
{
    const std::vector<GameStep> first = {{.address = kVolume, .values = {4}},
                                         {.address = kStart, .values = {kObject, 1}, .song_values = 0b10}};
    std::vector<std::vector<GameStep>> differing(8, first);
    differing[0].pop_back();
    differing[1][1].address = kJingle;
    differing[2][1].size = 4;
    differing[3][1].later_start = true;
    differing[4][1].song_values = 0b11;
    differing[5][1].values.push_back(0);
    differing[6][0].values[0] = 3;
    differing[7][1].values[0] = kObject + 4;
    std::vector<Starts> cases = {{}};
    for (const std::vector<GameStep>& start : differing)
    {
        cases.push_back({first, start});
    }

    const int threw = Refusals(cases, gsf::rip::SharedStartOperations);

    XSFLIB_CHECK(threw == 9);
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
    TestSharedStartValues();
    TestSharedStartStore();
    TestSharedStartRefusals();

    return xsflib::testing::Summary("game_steps");
}
