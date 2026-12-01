#pragma once

#include "Lane/Lane.h"

#include <cstddef>
#include <memory>
#include <optional>
#include <vector>

struct ScrollNoteSnapshot
{
    NoteId noteId{};
    std::size_t laneIndex{};
    RhythmTime timing{};
    RhythmTime expireTime{};
    RhythmDuration timeFromJudgement{};
    float normalizedTravel{};
    NoteState state{NoteState::Pending};
    std::optional<NoteProgress> progress;
    std::size_t processedTicks{};
};

struct ScrollGearSnapshot
{
    RhythmTime time{};
    std::vector<ScrollNoteSnapshot> notes;
};

class IScrollGearPresentation
{
public:
    virtual ~IScrollGearPresentation() = default;
    virtual void Present(const ScrollGearSnapshot& snapshot) = 0;
};

class ScrollGear final
{
public:
    Lane& CreateLane();
    [[nodiscard]] Lane* FindLane(std::size_t laneIndex) noexcept;
    [[nodiscard]] const Lane* FindLane(
        std::size_t laneIndex) const noexcept;
    [[nodiscard]] std::size_t LaneCount() const noexcept;
    [[nodiscard]] ConstPointeeView<Lane> Lanes() const noexcept;

    void Finalize();
    void Reset() noexcept;
    // Retires each lane's unfinalized notes in lane order; see Lane::RetireRemaining.
    template <class OnRetired>
    void RetireRemaining(const RhythmTime time, OnRetired &&onRetired)
    {
        for (const std::unique_ptr<Lane>& lane : lanes_)
        {
            lane->RetireRemaining(time, onRetired);
        }
    }
    [[nodiscard]] NoteProcessResult Update(
        RhythmTime time,
        std::span<const NoteAction> heldActions = {});
    [[nodiscard]] ScrollGearSnapshot BuildSnapshot(
        RhythmTime time,
        RhythmDuration approachDuration,
        RhythmDuration pastDuration = RhythmDuration::zero()) const;

private:
    // A heap Lane each, so the Lane& that CreateLane returns stays valid when later lanes grow the vector.
    std::vector<std::unique_ptr<Lane>> lanes_;
};
