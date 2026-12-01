#pragma once
#include "Automation/InterpolationExpression.h"
#include <map>
#include <string>
#include <string_view>

// What a display shows where a curve has no value. Load-time validation samples a curve at only 129 points, so it
// may still fail (a non-finite or out-of-range value) between them; the display then keeps that curve's last good
// value, else its validated From value, as play does (PlaySession::EvaluateTrack), and never throws for it.
class AutomationFallback final
{
  public:
    // The sampled value when it is good; otherwise the curve's fallback, after keeping the failure.
    [[nodiscard]] double Resolve(const EffectCommand &command, const InterpolationResult &sample);
    // The first failure since Clear as "file:line [target] cause" (PlaySession::AutomationError's form); empty when
    // every sample was good.
    [[nodiscard]] std::string_view Error() const noexcept
    {
        return error_;
    }
    void Clear() noexcept;

  private:
    void Record(const EffectCommand &command, std::string_view cause);
    // Keyed by the address of the command a caller sampled, which is only compared, never followed. The commands
    // belong to the caller's document, which clears this memory whenever it changes them.
    std::map<const EffectCommand *, double> lastValues_;
    std::string error_;
};
