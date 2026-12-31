#include "ReplayFormat.h"
#include <algorithm>
#include <array>
#include <concepts>
#include <cstdint>
#include <iterator>
#include <limits>
#include <string>
#include <utility>

namespace
{
    constexpr std::array<char, 4> Magic{'Y', 'M', 'R', 'P'};
    constexpr std::uint16_t FormatVersion = 1;
    // Far beyond any chart, and small enough that judging a damaged replay cannot overflow a time.
    constexpr RhythmTime LatestTime = std::chrono::hours{24 * 365};
    [[nodiscard]] constexpr bool IsUsableTime(const RhythmTime time) noexcept
    {
        return time >= -LatestTime && time <= LatestTime;
    }
    constexpr std::size_t BitsPerByte = 8;
    // A varint carries seven bits of the value in each byte; the top bit says that another byte follows.
    constexpr unsigned VarintBits = 7;
    constexpr std::uint8_t VarintMore = 0x80, VarintMask = 0x7F;

    // The stored numbers; a new kind goes last and raises FormatVersion.
    enum class StepKind : std::uint8_t
    {
        Press,
        Release,
        Clock,
        Pause,
        Resume,
        Skip,
        Rewind,
        Retire
    };
    // The shortest step: its kind and a one-byte time.
    constexpr std::size_t MinimumStepBytes = 2;

    [[nodiscard]] constexpr std::size_t HeldBytes(const std::size_t assignedKeys) noexcept
    {
        return (assignedKeys + BitsPerByte - 1) / BitsPerByte;
    }

    // The keys of every column in the format's order, without the unassigned slots: the bits of a clock step.
    [[nodiscard]] std::vector<PhysicalKey> AssignedKeys(const InputKeyOverrides &columns)
    {
        std::vector<PhysicalKey> assigned;
        for (const auto &[id, keys] : columns)
            std::ranges::copy_if(keys, std::back_inserter(assigned), [](const PhysicalKey key) { return key != 0; });
        return assigned;
    }

    class ByteWriter final
    {
      public:
        template <std::unsigned_integral T> void Integer(const T value)
        {
            for (std::size_t i = 0; i < sizeof(T); ++i)
                bytes_.push_back(static_cast<std::byte>(value >> (i * BitsPerByte)));
        }
        void Signed(const std::int64_t value)
        {
            // Zigzag: 0, -1, 1, -2 ... become 0, 1, 2, 3, so small steps either way stay short.
            auto left = (static_cast<std::uint64_t>(value) << 1) ^ static_cast<std::uint64_t>(value >> 63);
            while (left > VarintMask)
            {
                Integer(static_cast<std::uint8_t>((left & VarintMask) | VarintMore));
                left >>= VarintBits;
            }
            Integer(static_cast<std::uint8_t>(left));
        }
        [[nodiscard]] std::vector<std::byte> Take() { return std::move(bytes_); }

      private:
        std::vector<std::byte> bytes_;
    };

    // Reading past the end or an impossible value fails once and for all; the values read after it are zero.
    class ByteReader final
    {
      public:
        explicit ByteReader(const std::span<const std::byte> bytes) noexcept : bytes_(bytes)
        {
        }
        void Fail() noexcept { failed_ = true; }
        [[nodiscard]] bool Failed() const noexcept { return failed_; }
        [[nodiscard]] std::size_t Left() const noexcept { return bytes_.size(); }
        template <std::unsigned_integral T> [[nodiscard]] T Integer() noexcept
        {
            if (failed_ || bytes_.size() < sizeof(T))
            {
                failed_ = true;
                return 0;
            }
            T value{};
            for (std::size_t i = 0; i < sizeof(T); ++i)
                value = static_cast<T>(value | (static_cast<T>(std::to_integer<std::uint8_t>(bytes_[i]))
                                                << (i * BitsPerByte)));
            bytes_ = bytes_.subspan(sizeof(T));
            return value;
        }
        [[nodiscard]] std::int64_t Signed() noexcept
        {
            std::uint64_t value{};
            for (unsigned shift = 0; shift < std::numeric_limits<std::uint64_t>::digits; shift += VarintBits)
            {
                const auto byte = Integer<std::uint8_t>();
                value |= static_cast<std::uint64_t>(byte & VarintMask) << shift;
                if ((byte & VarintMore) == 0)
                    return static_cast<std::int64_t>(value >> 1) ^ -static_cast<std::int64_t>(value & 1);
            }
            failed_ = true;
            return 0;
        }
        // A yes or no stored as one byte.
        [[nodiscard]] bool Flag() noexcept
        {
            const auto value = Integer<std::uint8_t>();
            failed_ |= value > 1;
            return value != 0;
        }
        // A time `difference` away from `previous`.
        [[nodiscard]] RhythmTime TimeAfter(const RhythmTime previous) noexcept
        {
            const auto difference = Signed();
            const bool inRange = difference >= -2 * LatestTime.count() && difference <= 2 * LatestTime.count();
            const auto time = previous + RhythmTime{inRange ? difference : 0};
            failed_ |= !inRange || !IsUsableTime(time);
            return time;
        }

      private:
        std::span<const std::byte> bytes_; // style-allow(reference-member): one call
        bool failed_{};
    };

    // Writes one step of each kind; the time of the step before is kept between them.
    class StepWriter final
    {
      public:
        // Both are borrowed for one EncodeReplay call.
        StepWriter(ByteWriter &out, const std::span<const PhysicalKey> assigned) noexcept
            : out_(out), assigned_(assigned)
        {
        }
        void operator()(const AttemptInput &input)
        {
            Begin(input.edge == InputEdge::Pressed ? StepKind::Press : StepKind::Release, input.time);
            out_.Integer(static_cast<std::uint8_t>(input.key));
        }
        void operator()(const AttemptClock &clock)
        {
            Begin(StepKind::Clock, clock.time);
            std::array<std::uint8_t, HeldBytes(PhysicalKeySet::Capacity)> held{};
            for (std::size_t bit = 0; bit < assigned_.size(); ++bit)
                if (clock.heldKeys.Contains(assigned_[bit]))
                    held[bit / BitsPerByte] |= static_cast<std::uint8_t>(1U << (bit % BitsPerByte));
            for (std::size_t i = 0; i < HeldBytes(assigned_.size()); ++i)
                out_.Integer(held[i]);
        }
        void operator()(const AttemptPause &pause)
        {
            Begin(StepKind::Pause, pause.time);
            out_.Integer(static_cast<std::uint8_t>(pause.menuShown));
        }
        void operator()(const AttemptResume &resume) { Move(StepKind::Resume, resume.from, resume.to); }
        void operator()(const AttemptSkip &skip) { Move(StepKind::Skip, skip.from, skip.to); }
        void operator()(const AttemptRewind &rewind) { Move(StepKind::Rewind, rewind.from, rewind.to); }
        void operator()(const AttemptRetire &retire) { Begin(StepKind::Retire, retire.time); }

      private:
        void Begin(const StepKind kind, const RhythmTime time)
        {
            out_.Integer(static_cast<std::uint8_t>(kind));
            Time(time);
        }
        void Move(const StepKind kind, const RhythmTime from, const RhythmTime to)
        {
            Begin(kind, from);
            Time(to);
        }
        void Time(const RhythmTime time)
        {
            out_.Signed((time - previous_).count());
            previous_ = time;
        }
        ByteWriter &out_; // style-allow(reference-member): one call
        std::span<const PhysicalKey> assigned_; // style-allow(reference-member): one call
        RhythmTime previous_{};
    };

    // Reads the steps back. A failure is in the reader; the step then read is discarded with the rest.
    class StepReader final
    {
      public:
        // Both are borrowed for one DecodeReplay call.
        StepReader(ByteReader &in, const std::span<const PhysicalKey> assigned) noexcept : in_(in), assigned_(assigned)
        {
        }
        [[nodiscard]] AttemptStep Read()
        {
            // What follows each kind's time, in the order of StepKind.
            constexpr std::array Kinds{&StepReader::Press,  &StepReader::Release, &StepReader::Clock,
                                       &StepReader::Pause,  &StepReader::Resume,  &StepReader::Skip,
                                       &StepReader::Rewind, &StepReader::Retire};
            const auto kind = in_.Integer<std::uint8_t>();
            const auto time = Time();
            if (kind >= Kinds.size())
            {
                in_.Fail();
                return AttemptClock{};
            }
            return (this->*Kinds[kind])(time);
        }

      private:
        [[nodiscard]] AttemptStep Press(const RhythmTime time) { return AttemptInput{time, Key(), InputEdge::Pressed}; }
        [[nodiscard]] AttemptStep Release(const RhythmTime time)
        {
            return AttemptInput{time, Key(), InputEdge::Released};
        }
        [[nodiscard]] AttemptStep Clock(const RhythmTime time) { return AttemptClock{time, HeldKeys()}; }
        [[nodiscard]] AttemptStep Pause(const RhythmTime time) { return AttemptPause{time, in_.Flag()}; }
        [[nodiscard]] AttemptStep Resume(const RhythmTime from) { return AttemptResume{from, Time()}; }
        [[nodiscard]] AttemptStep Skip(const RhythmTime from) { return AttemptSkip{from, Time()}; }
        [[nodiscard]] AttemptStep Rewind(const RhythmTime from) { return AttemptRewind{from, Time()}; }
        [[nodiscard]] AttemptStep Retire(const RhythmTime time) { return AttemptRetire{time}; }
        [[nodiscard]] RhythmTime Time() noexcept
        {
            previous_ = in_.TimeAfter(previous_);
            return previous_;
        }
        [[nodiscard]] PhysicalKey Key() noexcept
        {
            const PhysicalKey key = in_.Integer<std::uint8_t>();
            if (std::ranges::find(assigned_, key) == assigned_.end())
                in_.Fail();
            return key;
        }
        [[nodiscard]] PhysicalKeySet HeldKeys()
        {
            PhysicalKeySet held;
            std::uint8_t bits{};
            for (std::size_t bit = 0; bit < assigned_.size(); ++bit)
            {
                if (bit % BitsPerByte == 0)
                    bits = in_.Integer<std::uint8_t>();
                if ((bits & 1U) != 0)
                    held.Insert(assigned_[bit]);
                bits >>= 1;
            }
            return held;
        }
        ByteReader &in_; // style-allow(reference-member): one call
        std::span<const PhysicalKey> assigned_; // style-allow(reference-member): one call
        RhythmTime previous_{};
    };

    void WriteColumns(ByteWriter &out, const InputKeyOverrides &columns)
    {
        out.Integer(static_cast<std::uint8_t>(columns.size()));
        for (const auto &[id, keys] : columns)
        {
            out.Integer(static_cast<std::uint8_t>(id.size()));
            for (const char c : id)
                out.Integer(static_cast<std::uint8_t>(c));
            out.Integer(static_cast<std::uint8_t>(keys.size()));
            for (const auto key : keys)
                out.Integer(static_cast<std::uint8_t>(key));
        }
    }

    // Columns out of order, named twice or not at all, and a key in two slots fail the reader.
    [[nodiscard]] InputKeyOverrides ReadColumns(ByteReader &in)
    {
        InputKeyOverrides columns;
        PhysicalKeySet used;
        std::string previous;
        for (auto left = in.Integer<std::uint8_t>(); left > 0 && !in.Failed(); --left)
        {
            std::string id(in.Integer<std::uint8_t>(), '\0');
            for (char &c : id)
                c = static_cast<char>(in.Integer<std::uint8_t>());
            if (id <= previous)
                in.Fail();
            std::vector<PhysicalKey> keys(in.Integer<std::uint8_t>());
            for (auto &key : keys)
            {
                key = in.Integer<std::uint8_t>();
                if (key != 0 && used.Contains(key))
                    in.Fail();
                used.Insert(key);
            }
            previous = id;
            columns.emplace(std::move(id), std::move(keys));
        }
        return columns;
    }
} // namespace

std::vector<std::byte> EncodeReplay(const AttemptReplay &replay)
{
    ByteWriter out;
    for (const char c : Magic)
        out.Integer(static_cast<std::uint8_t>(c));
    out.Integer(FormatVersion);
    out.Integer(static_cast<std::uint64_t>(replay.localOffsetChange.count()));
    WriteColumns(out, replay.keys);
    const auto steps = replay.log.Steps();
    out.Integer(static_cast<std::uint32_t>(steps.size()));
    const auto assigned = AssignedKeys(replay.keys);
    StepWriter writer(out, assigned);
    for (const auto &step : steps)
        std::visit(writer, step);
    return out.Take();
}

std::variant<AttemptReplay, ReplayProblem> DecodeReplay(const std::span<const std::byte> bytes)
{
    ByteReader in(bytes);
    for (const char c : Magic)
        if (in.Integer<std::uint8_t>() != static_cast<std::uint8_t>(c))
            return ReplayProblem::Damaged;
    const auto version = in.Integer<std::uint16_t>();
    if (version > FormatVersion)
        return ReplayProblem::UnknownVersion;
    if (version == 0)
        return ReplayProblem::Damaged;
    AttemptReplay replay;
    replay.localOffsetChange = RhythmDuration{static_cast<std::int64_t>(in.Integer<std::uint64_t>())};
    if (!IsUsableTime(replay.localOffsetChange))
        return ReplayProblem::Damaged;
    replay.keys = ReadColumns(in);
    const auto steps = in.Integer<std::uint32_t>();
    if (in.Failed() || steps > in.Left() / MinimumStepBytes)
        return ReplayProblem::Damaged;
    replay.log.Reserve(steps);
    const auto assigned = AssignedKeys(replay.keys);
    StepReader reader(in, assigned);
    for (std::uint32_t i = 0; i < steps && !in.Failed(); ++i)
        replay.log.Add(reader.Read());
    if (in.Failed() || in.Left() != 0)
        return ReplayProblem::Damaged;
    return replay;
}
