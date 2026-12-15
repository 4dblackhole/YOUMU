#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

// The editor arrangement the player chose ([Editor] in Option.ini). It is the player's, not the chart's: every chart
// opens with it.

// The effect rows of the Compose screen.
enum class EditorEffectRow : std::uint8_t
{
    Timing,
    Speed,
    Volume,
    AudioEffects,
    HitSounds,
    Zones,
};

// What Option.ini calls each row, in the default order.
struct EditorEffectRowName
{
    EditorEffectRow row;
    std::string_view name;
};
inline constexpr std::array EditorEffectRowNames{
    EditorEffectRowName{EditorEffectRow::Timing, "Timing"},
    EditorEffectRowName{EditorEffectRow::Speed, "Speed"},
    EditorEffectRowName{EditorEffectRow::Volume, "Volume"},
    EditorEffectRowName{EditorEffectRow::AudioEffects, "AudioFX"},
    EditorEffectRowName{EditorEffectRow::HitSounds, "HitSounds"},
    EditorEffectRowName{EditorEffectRow::Zones, "Zones"},
};

// The order of the effect rows from the top. It always holds every row once.
class EditorRowOrder final
{
  public:
    using Rows = std::array<EditorEffectRow, EditorEffectRowNames.size()>;

    // The default order.
    constexpr EditorRowOrder() noexcept : EditorRowOrder(std::span<const EditorEffectRow>{}) {}
    // The given rows first (a repeated one counts once), then the missing ones in the default order.
    constexpr explicit EditorRowOrder(const std::span<const EditorEffectRow> first) noexcept
    {
        std::size_t count = 0;
        const auto add = [this, &count](const EditorEffectRow row) {
            const auto end = rows_.begin() + static_cast<std::ptrdiff_t>(count);
            if (std::find(rows_.begin(), end, row) == end)
                rows_[count++] = row;
        };
        for (const EditorEffectRow row : first)
            add(row);
        for (const auto &known : EditorEffectRowNames)
            add(known.row);
    }
    [[nodiscard]] constexpr const Rows &FromTop() const noexcept { return rows_; }
    [[nodiscard]] bool operator==(const EditorRowOrder &) const = default;

  private:
    Rows rows_{};
};

// The height above the Compose screen's divider, in logical pixels of the 720-high frame: a whole number of steps, or
// the maximum.
inline constexpr int MinEditorSplitHeight = 240;
inline constexpr int MaxEditorSplitHeight = 396;
inline constexpr int EditorSplitHeightStep = 8;
inline constexpr int DefaultEditorSplitHeight = 360;
// The usable height nearest to the given one.
[[nodiscard]] constexpr int FitEditorSplitHeight(const int height) noexcept
{
    const int inRange = std::clamp(height, MinEditorSplitHeight, MaxEditorSplitHeight);
    const int stepped = (inRange + EditorSplitHeightStep / 2) / EditorSplitHeightStep * EditorSplitHeightStep;
    return std::min(stepped, MaxEditorSplitHeight);
}

struct EditorLayoutSettings
{
    int splitHeight{DefaultEditorSplitHeight};
    EditorRowOrder rowOrder;
    // Whether edits make Compose's Preview again; off, it keeps the play it shows until turned on.
    bool previewLive{true};
    [[nodiscard]] bool operator==(const EditorLayoutSettings &) const = default;
};
