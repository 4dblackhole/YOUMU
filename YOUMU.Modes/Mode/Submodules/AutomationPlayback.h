#pragma once
#include "Automation/InterpolationExpression.h"
#include "Mode/Submodules/PlaySessionTypes.h"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

class PlaySession;
struct CompiledEffectCommand;

// Plays a session's effects in one attempt: what each automation target is at a time. It remembers each track's last
// good value and the first failure, so it is the attempt's state, not the chart's. Whenever the session starts over
// (a restart, a rewind, new effects; PlaySession::AutomationRevision) the next call starts over too.
class AutomationPlayback final
{
  public:
    // session: lent for this object's whole life; moving this object keeps the borrow.
    explicit AutomationPlayback(const PlaySession &session) noexcept;

    // The reference remains valid until the next evaluation.
    [[nodiscard]] const std::vector<AutomationValue> &Evaluate(RhythmTime time);
    [[nodiscard]] bool IsHighlightActive(RhythmTime time);
    // The first failure since the session last started over: "file:line [target] cause", or empty.
    [[nodiscard]] std::string_view Error() const noexcept;
    // The "file:line" prefix of Error and the rest after it, for a display that names both.
    [[nodiscard]] std::string_view ErrorLocation() const noexcept;
    [[nodiscard]] std::string_view ErrorCause() const noexcept;

  private:
    struct Fault
    {
        std::string text;
        std::size_t locationLength{};
    };
    // Whether the state still belongs to the session's current start.
    [[nodiscard]] bool Current() const noexcept;
    // Starts over when the session did.
    void Follow();
    [[nodiscard]] static InterpolationResult Interpolate(const CompiledEffectCommand &command,
                                                         RhythmTime time) noexcept;
    double EvaluateTrack(std::size_t effectIndex, std::size_t trackIndex, RhythmTime time);
    // Keeps only the first failure.
    void RecordError(const CompiledEffectCommand &effect, std::string_view cause);

    // style-allow(reference-member): domain library: no engine dependency
    std::reference_wrapper<const PlaySession> session_;
    // The session's AutomationRevision this state belongs to; none before the first call.
    std::optional<std::uint64_t> revision_;
    // The time values was computed at, kept for the next call at the same time.
    std::optional<RhythmTime> time_;
    std::vector<AutomationValue> values_;
    std::vector<std::pair<std::size_t, std::size_t>> indices_;
    std::vector<std::optional<double>> lastValues_;
    std::optional<Fault> fault_;
};
