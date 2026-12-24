#pragma once
#include "Mode/Results/IPlayResult.h"
#include "Taiko/Submodules/TaikoNoteDefinition.h"
#include <array>
#include <optional>

enum class TaikoResultGroup : std::size_t
{
    Normal,
    Big,
    Roll,
    Count
};
struct TaikoNoteResult
{
    NoteId id{};
    TaikoNoteType type{};
    RhythmTime time{};
    bool processed{};
    NoteState finalState{NoteState::Pending};
    AccuracyScore accuracy;
    NoteAccuracyTarget target;
    std::size_t acceptedHits{};
    std::size_t acceptedTicks{};
    // The note added to the combo: GOOD or better for hit notes, OK for long notes.
    bool comboCounted{};
};
struct TaikoGroupResult
{
    std::size_t total{};
    std::size_t processed{};
    AccuracyScore accuracy;
    // Notes that added to the combo: GOOD or better for hit notes, OK for long notes.
    std::size_t succeeded{};
};
struct TimingErrorSample
{
    NoteId noteId{};
    std::size_t hitIndex{};
    RhythmTime inputTime{};
    RhythmDuration error{};
    JudgementGrade grade{};
    AccuracyScore accuracy;
};
class TaikoPlayResult final : public IPlayResult
{
  public:
    static constexpr std::string_view MaxJudgement = "Judgements.MAX";
    std::string_view ModeId() const noexcept override
    {
        return "Taiko";
    }
    const PlayResultSummary &Summary() const noexcept override
    {
        return summary;
    }
    // MAX..BAD, then the long-note OK, MISS and the empty-hit POOR.
    std::vector<JudgementCount> JudgementCounts() const override
    {
        return {{MaxJudgement, judgements[0]}, {"Judgements.PERFECT", judgements[1]},
                {"Judgements.GREAT", judgements[2]}, {"Judgements.GOOD", judgements[3]},
                {"Judgements.BAD", judgements[4]}, {"Judgements.OK", okCount},
                {"Judgements.MISS", judgements[5]}, {"Judgements.POOR", poorCount}};
    }
    // TaikoResultArchive's text (SaveTaikoResultDetail).
    std::string SaveDetail() const override;
    PlayResultSummary summary;
    std::vector<TaikoNoteResult> notes;
    std::array<TaikoGroupResult, static_cast<std::size_t>(TaikoResultGroup::Count)> groups{};
    // MAX..BAD count graded hits, MISS counts failed logical completions.
    // Long-note completion is counted once as OK/MISS, never as another head hit.
    std::array<std::size_t, 6> judgements{};
    std::size_t okCount{};
    std::size_t poorCount{};
    std::size_t acceptedTicks{};
    std::size_t missedTicks{};
    std::vector<TimingErrorSample> timingErrors;
    std::optional<double> meanErrorMilliseconds;
    std::optional<double> varianceMillisecondsSquared;
    std::optional<double> standardDeviationMilliseconds;
};
TaikoResultGroup ResultGroup(TaikoNoteType type) noexcept;
