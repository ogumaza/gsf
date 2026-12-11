// SPDX-License-Identifier: MIT

#include "rip/game_steps.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

#include "agblib/agb/game_steps.h"

#include "rip/stub.h"

namespace gsf::rip
{
namespace
{

using agblib::agb::GameStep;

// The most arguments that a step of the game passes: the stub's calls take r0 to r3.
constexpr size_t kMaxArguments = 4;

// Returns true if the game's code takes value `place` of `step` from the song (GameStep::song_values).
bool IsSongValue(const GameStep& step, size_t place)
{
    return place < 8 * sizeof(step.song_values) && ((step.song_values >> place) & 1u) != 0;
}

// Returns the store at `place` of every song's start, with each song's value from a table, where every start has a
// store of one address and size there. Returns nothing where the first start's step there is a call.
std::optional<Operation> StoreFromTable(const std::vector<std::vector<GameStep>>& starts, size_t place)
{
    if (starts.empty() || place >= starts[0].size() || starts[0][place].size == 0)
    {
        return std::nullopt;
    }

    const GameStep& first = starts[0][place];
    std::vector<uint32_t> values;
    for (const std::vector<GameStep>& start : starts)
    {
        if (place >= start.size() || start[place].address != first.address || start[place].size != first.size ||
            start[place].later_start != first.later_start)
        {
            throw std::logic_error(
                "a store of a song's start has to be in every song's start, at one address and size");
        }

        values.push_back(start[place].values.at(0));
    }

    Operation store = Operation::Store(first.address, SongTable(std::move(values)), first.size);
    store.later_start = first.later_start;
    return store;
}

// Returns true if `step` makes the same step as `first`: the same address, size, marks and count of values, and the
// same value at each place that `first` doesn't mark as the song's.
bool SameStep(const GameStep& first, const GameStep& step)
{
    if (step.address != first.address || step.size != first.size || step.later_start != first.later_start ||
        step.song_values != first.song_values || step.values.size() != first.values.size())
    {
        return false;
    }

    for (size_t place = 0; place < first.values.size(); place++)
    {
        if (!IsSongValue(first, place) && step.values[place] != first.values[place])
        {
            return false;
        }
    }

    return true;
}

} // namespace

std::vector<Operation> StepOperations(std::span<const GameStep> steps)
{
    std::vector<Operation> operations;
    for (const GameStep& step : steps)
    {
        Operation operation = step.size == 0 ? Operation::Call(step.address, Constants(step.values))
                                             : Operation::Store(step.address, {step.values.at(0)}, step.size);
        operation.later_start = step.later_start;
        operations.push_back(std::move(operation));
    }

    return operations;
}

std::vector<Operation> SongStartOperations(const std::vector<std::vector<GameStep>>& starts)
{
    size_t places = 0;
    for (const std::vector<GameStep>& start : starts)
    {
        places = std::max(places, start.size());
    }

    std::vector<Operation> operations;
    for (size_t place = 0; place < places; place++)
    {
        std::optional<Operation> store = StoreFromTable(starts, place);
        if (store)
        {
            operations.push_back(std::move(*store));
            continue;
        }

        std::vector<uint32_t> routines(starts.size(), 0);
        std::vector<std::vector<uint32_t>> arguments(kMaxArguments, std::vector<uint32_t>(starts.size(), 0));
        size_t argument_count = 0;
        for (size_t song = 0; song < starts.size(); song++)
        {
            if (place >= starts[song].size())
            {
                continue;
            }

            const GameStep& step = starts[song][place];
            if (step.size != 0 || step.values.size() > kMaxArguments || step.later_start)
            {
                throw std::logic_error(
                    "a song's start is calls of up to four arguments, and stores that every song makes");
            }

            routines[song] = step.address;
            for (size_t a = 0; a < step.values.size(); a++)
            {
                arguments[a][song] = step.values[a];
            }

            argument_count = std::max(argument_count, step.values.size());
        }

        std::vector<Value> values;
        for (size_t a = 0; a < argument_count; a++)
        {
            values.push_back(SongTable(std::move(arguments[a])));
        }

        operations.push_back(Operation::CallFromTable(std::move(routines), std::move(values)));
    }

    return operations;
}

std::vector<Operation> SharedStartOperations(const std::vector<std::vector<GameStep>>& starts)
{
    if (starts.empty())
    {
        throw std::logic_error("a start that every song shares requires a song");
    }

    const std::vector<GameStep>& first = starts[0];
    for (const std::vector<GameStep>& start : starts)
    {
        if (!std::equal(first.begin(), first.end(), start.begin(), start.end(), SameStep))
        {
            throw std::logic_error(
                "every song's start has to make the same steps, with the same values where the "
                "song doesn't set them");
        }
    }

    std::vector<Operation> operations = StepOperations(first);
    for (size_t step = 0; step < first.size(); step++)
    {
        for (size_t place = 0; place < first[step].values.size(); place++)
        {
            if (!IsSongValue(first[step], place))
            {
                continue;
            }

            std::vector<uint32_t> table;
            table.reserve(starts.size());
            for (const std::vector<GameStep>& start : starts)
            {
                table.push_back(start[step].values[place]);
            }

            operations[step].values[place] = SongTable(std::move(table));
        }
    }

    return operations;
}

} // namespace gsf::rip
