#include "Audio/TimelineCursor.h"
#include "TestSupport.h"

#include <cstddef>
#include <vector>

namespace tests
{
    namespace
    {
        struct Item
        {
            RhythmTime time{};
        };
        // Items every `step` from 0.
        std::vector<Item> Every(const RhythmDuration step, const std::size_t count)
        {
            std::vector<Item> items(count);
            for (std::size_t index = 0; index < count; ++index)
                items[index].time = step * static_cast<RhythmDuration::rep>(index);
            return items;
        }
        // What one call hands out.
        std::vector<RhythmTime> Taken(TimelineCursor &cursor, const std::vector<Item> &items, const RhythmTime time,
                                      const double rate = 1.0)
        {
            std::vector<RhythmTime> taken;
            cursor.Advance(items, &Item::time, time, rate, [&](const Item &item) { taken.push_back(item.time); });
            return taken;
        }
        constexpr RhythmDuration Step{100'000};
    }

    // Every item is handed out once, half a second of real time before it, whatever the frames are.
    void TestTimelineCursorHorizon()
    {
        const auto items = Every(Step, 100);
        TimelineCursor cursor;
        cursor.Seek(items, &Item::time, RhythmTime{});
        Require(Taken(cursor, items, RhythmTime{}).size() == 6, "The items up to the horizon, its end included.");
        Require(Taken(cursor, items, RhythmTime{}).empty(), "No item is handed out twice.");
        Require(Taken(cursor, items, RhythmTime{99'999}).empty(), "The next one is not due yet.");
        Require(Taken(cursor, items, RhythmTime{100'000}) == std::vector{RhythmTime{600'000}}, "It comes at its time.");

        // Twice the speed looks twice as far in chart time, which is the same real time; half looks half as far.
        for (const auto &[rate, count] : {std::pair{2.0, std::size_t{11}}, {0.5, std::size_t{3}}})
        {
            cursor.Seek(items, &Item::time, RhythmTime{});
            Require(Taken(cursor, items, RhythmTime{}, rate).size() == count, "The horizon is real time.");
        }

        std::size_t taken = 0;
        cursor.Seek(items, &Item::time, RhythmTime{});
        for (RhythmTime now{}; now < items.back().time; now += RhythmDuration{7'001})
            taken += Taken(cursor, items, now).size();
        Require(taken == items.size(), "A whole run hands out every item exactly once.");
    }

    // A move starts from its place; a stop longer than the horizon is no burst of late sounds.
    void TestTimelineCursorMoves()
    {
        const auto items = Every(Step, 100);
        TimelineCursor cursor;
        cursor.Seek(items, &Item::time, RhythmTime{});
        static_cast<void>(Taken(cursor, items, RhythmTime{}));

        cursor.Seek(items, &Item::time, RhythmTime{5'000'000});
        Require(Taken(cursor, items, RhythmTime{5'000'000}).front() == RhythmTime{5'000'000},
                "A move forward begins with the item at its place.");
        cursor.Seek(items, &Item::time, RhythmTime{150'000});
        Require(Taken(cursor, items, RhythmTime{150'000}).front() == RhythmTime{200'000},
                "A move back begins with the next item after its place, already handed out or not.");

        const auto late = Taken(cursor, items, RhythmTime{3'050'000});
        Require(late.size() == 5 && late.front() == RhythmTime{3'100'000}, "What a long stop has passed is dropped.");
        cursor.Seek(items, &Item::time, RhythmTime::max());
        Require(Taken(cursor, items, RhythmTime{}).empty(), "After the last item nothing is left.");
        Require(Taken(cursor, {}, RhythmTime{}).empty(), "An empty list hands out nothing.");
    }
}
