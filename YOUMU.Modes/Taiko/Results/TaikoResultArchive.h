#pragma once
#include "TaikoPlayResult.h"
#include <memory>
#include <string>
#include <string_view>
#include <variant>

// The detail a local record keeps beside its summary columns so the result screen can be shown
// again: judgement and tick counts, group accuracies, timing samples and statistics, HP gauges
// and curve, end reason, times and control markers. Per-note results stay out; the inputs and the
// key mapping are in the record's replay (Mode/Replay/ReplayFormat.h). The text is versioned and ASCII.
[[nodiscard]] std::string SaveTaikoResultDetail(const TaikoPlayResult &result);
// Rebuilds a result from the summary its record columns restored and the saved detail.
// A damaged detail, or one of an unknown version, is refused with the reason.
[[nodiscard]] std::variant<std::unique_ptr<TaikoPlayResult>, std::string> LoadTaikoResultDetail(
    PlayResultSummary summary, std::string_view detail);
