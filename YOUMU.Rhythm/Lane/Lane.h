#pragma once

#include "Note/Submodules/INote.h"

#include <cstddef>
#include <memory>
#include <optional>
#include <ranges>
#include <span>
#include <vector>

// Reads an owned element through a const reference, so a read-only view cannot change what its owner holds.
struct ConstPointee
{
    template <class T>
    [[nodiscard]] const T &operator()(const std::unique_ptr<T> &owned) const noexcept
    {
        return *owned;
    }
};

// Borrows the owner's vector: valid only while the owner lives and adds no element.
template <class T>
using ConstPointeeView =
    std::ranges::transform_view<std::ranges::ref_view<const std::vector<std::unique_ptr<T>>>, ConstPointee>;

class Lane final
{
  public:
    explicit Lane(std::size_t id = 0) noexcept;

    [[nodiscard]] std::size_t Id() const noexcept;
    void AddNote(std::unique_ptr<INote> note);
    void Finalize();
    void Reset() noexcept;

    [[nodiscard]] NoteProcessResult ProcessInput(
        const RhythmInputEvent &input, std::span<const NoteAction> heldBeforeInput = {});
    [[nodiscard]] NoteProcessResult Update(RhythmTime time,
                                           std::span<const NoteAction> heldActions = {});

    [[nodiscard]] bool Empty() const noexcept;
    [[nodiscard]] std::size_t CurrentIndex() const noexcept;
    [[nodiscard]] INote *CurrentNote() noexcept;
    [[nodiscard]] const INote *CurrentNote() const noexcept;
    [[nodiscard]] ConstPointeeView<INote> Notes() const noexcept;

    // Marks every note that has not finalized as missed at time, in lane order, and hands each
    // note's result to onRetired before the next note retires.
    template <class OnRetired>
    void RetireRemaining(const RhythmTime time, OnRetired &&onRetired)
    {
        for (const std::unique_ptr<INote> &note : notes_)
        {
            if (note->Accuracy().finalized)
                continue;
            const NoteProcessResult result = note->MarkMissed(time);
            onRetired(result);
        }
    }

  private:
    friend class ScrollGear;

    void AdvancePastTerminalNotes() noexcept;
    // The note the focus moves to at time: the current one, or the first later one within GOOD once the current one is
    // a late BAD.
    [[nodiscard]] std::size_t GoodFocusIndex(RhythmTime time) const noexcept;
    // The first note after the current one whose own GOOD range around its head holds time; none when there is none
    // or a live long note comes before it.
    [[nodiscard]] std::optional<std::size_t> FirstGoodNoteAfterCurrent(RhythmTime time) const noexcept;
    void ResolveFocus(RhythmTime time, RhythmTime updateTime,
                      std::span<const NoteAction> heldActions, NoteProcessResult &result);
    [[nodiscard]] NoteEvent MakeEarlyBadEvent(const INote &note,
                                              const JudgementResult &judgement,
                                              RhythmTime time) const noexcept;

    std::size_t id_{};
    std::vector<std::unique_ptr<INote>> notes_;
    // Prefix maximum lets ScrollGear skip terminal history without
    // assuming that note expiry is ordered by head timing. Overlapping
    // long notes can otherwise hide an older, still-visible tail.
    std::vector<RhythmTime> latestExpireThrough_;
    RhythmDuration maximumGoodHalfWindow_{};
    std::size_t currentIndex_{};
    bool finalized_{};
};
