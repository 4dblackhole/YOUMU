#pragma once
#include "PhantomCore.h"
#include "Presentation/UiTheme.h"
#include "Texts/TextCatalog.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

// The difficulty panel's list of the ways of playing (타법): a name and its physical, reading and total value a row,
// scrolled past the rows that fit. The Canvas owns the nodes.
class DifficultyStyleList final
{
  public:
    static constexpr std::size_t ValueCount = 3;
    struct Row
    {
        std::size_t style{}; // An index of DifficultyRules::Styles().
        std::wstring name;
        std::array<std::optional<double>, ValueCount> values;
    };

    // The height that shows this many rows without scrolling.
    [[nodiscard]] static constexpr float HeightFor(const std::size_t rows) noexcept
    {
        return HeadHeight + RowPitch * static_cast<float>(rows);
    }

    // theme outlives the list; body is the panel's, whose Canvas goes after the list.
    DifficultyStyleList(const UiTheme &theme, PhantomCore::Visual2DNode &body);
    void RefreshTexts(const TextCatalog &texts);
    // area: from the body's top left.
    void Layout(PhantomCore::Rect area);
    // The rows in this order; `chosen` is the style whose row stands out.
    void Show(std::span<const Row> rows, std::optional<std::size_t> chosen);
    void ScrollToTop();
    // Changes when the rows scroll.
    [[nodiscard]] std::uint64_t ScrollRevision() const;
    // The style whose row was clicked.
    [[nodiscard]] std::optional<std::size_t> Clicked(const PhantomCore::Action &action) const;

  private:
    static constexpr float RowPitch = 24, HeadHeight = 24;
    struct RowNodes
    {
        std::size_t style{};
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> row, mark, name;
        std::array<PhantomCore::Borrowed<PhantomCore::Visual2DNode>, ValueCount> values;
    };
    void AddRow();
    void PlaceRow(const RowNodes &nodes, std::size_t index);
    void PaintRow(const RowNodes &nodes, bool chosen);

    PhantomCore::Borrowed<const UiTheme> theme_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> body_, view_, scrollbar_;
    std::array<PhantomCore::Borrowed<PhantomCore::Visual2DNode>, ValueCount> captions_;
    // One per row ever shown; the first shown_ of them are.
    std::vector<RowNodes> rows_;
    std::size_t shown_{};
};
