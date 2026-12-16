#include "Lane/Lane.h"
#include "Note/Submodules/NoteAccuracyKinds.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace
{
// A note whose inputs are all timing hits has no live body to hold the focus.
[[nodiscard]] bool IsTimingNote(const INote &note) noexcept
{
    return AccuracyKindOf(note.Accuracy().target.kind).IsTimingNote();
}
} // namespace

Lane::Lane(const std::size_t id) noexcept
    : id_(id)
{
}

std::size_t Lane::Id() const noexcept
{
    return id_;
}

void Lane::AddNote(std::unique_ptr<INote> note)
{
    if (finalized_)
    {
        throw std::logic_error(
            "A finalized lane cannot accept additional notes.");
    }
    if (note == nullptr)
    {
        throw std::invalid_argument("A lane cannot own a null note.");
    }
    notes_.push_back(std::move(note));
}

void Lane::Finalize()
{
    std::ranges::stable_sort(
        notes_,
        [](const std::unique_ptr<INote>& left,
           const std::unique_ptr<INote>& right)
        {
            if (left->Timing() != right->Timing())
            {
                return left->Timing() < right->Timing();
            }
            return left->Id() < right->Id();
        });
    latestExpireThrough_.clear();
    latestExpireThrough_.reserve(notes_.size());
    maximumGoodHalfWindow_ = RhythmDuration::zero();
    for (const std::unique_ptr<INote>& note : notes_)
    {
        const RhythmTime expireTime = note->ExpireTime();
        maximumGoodHalfWindow_ = std::max(maximumGoodHalfWindow_,
                                         note->Profile().HalfWindow(JudgementGrade::Good));
        latestExpireThrough_.push_back(
            latestExpireThrough_.empty()
                ? expireTime
                : std::max(latestExpireThrough_.back(), expireTime));
    }
    finalized_ = true;
    Reset();
}

void Lane::Reset() noexcept
{
    for (const std::unique_ptr<INote>& note : notes_)
    {
        note->Reset();
    }
    currentIndex_ = 0;
}

NoteProcessResult Lane::ProcessInput(const RhythmInputEvent& input,
                                     const std::span<const NoteAction> heldBeforeInput)
{
    if (!finalized_)
    {
        throw std::logic_error(
            "Finalize the lane before processing input.");
    }

    NoteProcessResult result;
    ResolveFocus(input.time,
                 input.time == RhythmTime::min() ? input.time : input.time - RhythmDuration{1},
                 heldBeforeInput, result);
    INote* current = CurrentNote();
    if (current == nullptr)
    {
        return result;
    }

    const JudgementResult currentJudgement = current->Preview(input);

    // An early Bad is reported as an attempt, but it deliberately keeps
    // focus on the same note so one premature press cannot start a bad
    // judgement cascade through a dense pattern. Only a note that judges
    // timing has one: BAD is a timing mistake (user decision), and rolls,
    // balloons and tick rolls judge no timing.
    const bool earlyBadWindow = current->Accuracy().JudgesTiming() &&
                                currentJudgement.grade == JudgementGrade::Bad &&
                                currentJudgement.signedError < RhythmDuration::zero();
    // A wrong colour's press in this window is a POOR, not an early BAD (user decision);
    // the note's rule rejects it below and the note marks it.
    if (earlyBadWindow && !current->IsWrongPress(input))
    {
        result.events.push_back(MakeEarlyBadEvent(
            *current,
            currentJudgement,
            input.time));
        // Only a press is an early BAD. Releasing the previous note's key
        // often lands in this window; its event stays for consumers, which
        // already ignore it, but it must not turn the next press into a
        // BAD recovery.
        if (input.edge == InputEdge::Pressed)
            current->RecordEarlyBad();
        return result;
    }

    result.Append(current->ProcessInput(input));
    AdvancePastTerminalNotes();
    return result;
}

NoteProcessResult Lane::Update(
    const RhythmTime time,
    const std::span<const NoteAction> heldActions)
{
    if (!finalized_)
    {
        throw std::logic_error("Finalize the lane before updating it.");
    }

    NoteProcessResult result;
    ResolveFocus(time, time, heldActions, result);
    return result;
}

std::size_t Lane::GoodFocusIndex(const RhythmTime time) const noexcept
{
    const INote *current = CurrentNote();
    if (!current || !IsTimingNote(*current))
        return currentIndex_;
    const auto judgement = current->Profile().Evaluate(current->Timing(), time);
    if (judgement.grade != JudgementGrade::Bad || judgement.signedError <= RhythmDuration::zero())
        return currentIndex_;
    return FirstGoodNoteAfterCurrent(time).value_or(currentIndex_);
}

std::optional<std::size_t> Lane::FirstGoodNoteAfterCurrent(const RhythmTime time) const noexcept
{
    const auto lower = time < RhythmTime::min() + maximumGoodHalfWindow_
                           ? RhythmTime::min() : time - maximumGoodHalfWindow_;
    const auto upper = time > RhythmTime::max() - maximumGoodHalfWindow_
                           ? RhythmTime::max() : time + maximumGoodHalfWindow_;
    const auto first = notes_.begin() + static_cast<std::ptrdiff_t>(currentIndex_ + 1);
    const auto candidate = std::lower_bound(first, notes_.end(), lower,
        [](const auto &note, RhythmTime boundary) { return note->Timing() < boundary; });
    // A live long-note body keeps its existing focus policy through the tail.
    for (auto note = first; note != candidate; ++note)
        if (!IsTimingNote(**note) && time <= (*note)->ExpireTime())
            return std::nullopt;
    for (auto note = candidate; note != notes_.end() && (*note)->Timing() <= upper; ++note)
    {
        if ((*note)->Profile().IsWithin(JudgementGrade::Good, (*note)->Timing(), time))
            return static_cast<std::size_t>(note - notes_.begin());
        if (!IsTimingNote(**note) && time <= (*note)->ExpireTime())
            break;
    }
    return std::nullopt;
}

void Lane::ResolveFocus(const RhythmTime time, const RhythmTime updateTime,
                        const std::span<const NoteAction> heldActions, NoteProcessResult &result)
{
    AdvancePastTerminalNotes();
    while (INote* current = CurrentNote())
    {
        // Inputs use the pre-edge time/state so an exact-time hold tick is
        // still evaluated by the rule after the incoming key transition.
        result.Append(current->Update({updateTime, heldActions}));
        if (current->State() == NoteState::Completed ||
            current->State() == NoteState::Missed)
        {
            ++currentIndex_;
            continue;
        }
        // A roll that took all its hits leaves the next note to the next input once that note is within GOOD
        // (user decision), as a late BAD does below; an unfilled one keeps the focus to its tail.
        if (current->CanFinishEarly() && FirstGoodNoteAfterCurrent(time))
        {
            result.Append(current->FinishEarly(time));
            ++currentIndex_;
            continue;
        }
        const auto target = GoodFocusIndex(time);
        if (time > current->ExpireTime() || target > currentIndex_)
        {
            result.Append(current->MarkMissed(time));
            ++currentIndex_;
            continue;
        }
        break;
    }
}

bool Lane::Empty() const noexcept
{
    return notes_.empty();
}

std::size_t Lane::CurrentIndex() const noexcept
{
    return currentIndex_;
}

INote* Lane::CurrentNote() noexcept
{
    return currentIndex_ < notes_.size()
        ? notes_[currentIndex_].get()
        : nullptr;
}

const INote* Lane::CurrentNote() const noexcept
{
    return currentIndex_ < notes_.size() ? notes_[currentIndex_].get() : nullptr;
}

ConstPointeeView<INote> Lane::Notes() const noexcept
{
    return notes_ | std::views::transform(ConstPointee{});
}

void Lane::AdvancePastTerminalNotes() noexcept
{
    while (currentIndex_ < notes_.size())
    {
        const NoteState state = notes_[currentIndex_]->State();
        if (state != NoteState::Completed && state != NoteState::Missed)
        {
            break;
        }
        ++currentIndex_;
    }
}

NoteEvent Lane::MakeEarlyBadEvent(
    const INote& note,
    const JudgementResult& judgement,
    const RhythmTime time) const noexcept
{
    return NoteEvent{
        note.Id(),
        NoteEventType::InputRejected,
        note.State(),
        note.State(),
        judgement,
        time};
}
