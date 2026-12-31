#pragma once
#include "PhantomCore.h"
#include "Presentation/UiKit.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// The rows of a long list, all of one height, in a scroll view of its own. It makes only the rows that fit in view and
// one more, and a row that scrolls out is given the entry that comes in, so a list costs what its view costs however
// long it is. Row is the list's own struct of nodes with a `box`, the row's node, which this places and shows.
template <class Row> class RowPool final
{
  public:
    // Makes a row's nodes in its box, which already has its size.
    using MakeRow = std::function<Row(PhantomCore::Visual2DNode &box)>;

    // theme outlives the list; parent's Canvas goes after it.
    RowPool(const UiTheme &theme, PhantomCore::Visual2DNode &parent, const float rowHeight, std::string name, MakeRow make)
        : theme_(theme), name_(std::move(name)), rowHeight_(rowHeight), make_(std::move(make)),
          view_(ui_kit::ScrollView(parent, {}, PhantomCore::ScrollAxis::Vertical, rowHeight, name_)),
          bar_(ui_kit::Scrollbar(theme, *view_, {}, name_ + ".Scrollbar"))
    {
    }
    RowPool(const RowPool &) = delete;
    RowPool &operator=(const RowPool &) = delete;

    // bounds are the parent's own (from its bottom left). The bar stands at the right edge, over the rows' last pixels.
    void SetBounds(const PhantomCore::Rect bounds)
    {
        view_->SetBounds(bounds);
        const float bar = theme_->Scrollbar(PhantomCore::ScrollAxis::Vertical).thickness;
        bar_->SetBounds({bounds.width - bar, 0, bar, bounds.height});
        View().SetViewportLength(bounds.height);
        const auto needed = static_cast<std::size_t>(std::ceil(bounds.height / rowHeight_)) + 1;
        while (slots_.size() < needed)
        {
            auto &box = PhantomCore::CreateButton(View().Content(), {0, 0, bounds.width, rowHeight_}, L"", name_ + ".Row");
            box.SetVisible(false);
            slots_.push_back({make_(box), std::nullopt});
        }
        ShowAgain();
    }
    // How many entries there are. Every row takes its entry again.
    void SetCount(const std::size_t count)
    {
        count_ = count;
        View().SetContentLength(rowHeight_ * static_cast<float>(count));
        ShowAgain();
    }
    void ShowAgain() noexcept
    {
        for (auto &slot : slots_)
            slot.entry.reset();
        followed_.reset();
    }
    // Gives each row in view its entry: show(row, index) for the rows that have another one than before, gone(row) for
    // those that have none any more.
    template <class Show, class Gone> void Follow(Show &&show, Gone &&gone)
    {
        if (followed_ == View().Revision())
            return;
        followed_ = View().Revision();
        const auto first = static_cast<std::size_t>(View().Offset() / rowHeight_);
        for (std::size_t place = 0; place < slots_.size(); ++place)
        {
            // Entry n is always in slot n % size, so scrolling by a row changes one slot.
            const std::size_t entry = first + (place + slots_.size() - first % slots_.size()) % slots_.size();
            Slot &slot = slots_[place];
            const bool used = entry < count_;
            slot.row.box->SetVisible(used);
            if (!used)
            {
                slot.entry.reset();
                gone(slot.row);
                continue;
            }
            if (slot.entry == entry)
                continue;
            slot.entry = entry;
            const float top = rowHeight_ * static_cast<float>(entry);
            slot.row.box->SetPosition({0, view_->NodeSize().height - top - rowHeight_});
            show(slot.row, entry);
        }
    }
    // each(row, index) for the rows that show an entry.
    template <class Each> void ForEach(Each &&each)
    {
        for (auto &slot : slots_)
            if (slot.entry)
                each(slot.row, *slot.entry);
    }
    void ScrollToShow(const std::size_t index)
    {
        const float top = rowHeight_ * static_cast<float>(index);
        static_cast<void>(View().ScrollToShow(top, top + rowHeight_));
    }
    void ScrollToStart() { static_cast<void>(View().SetOffset(0)); }
    [[nodiscard]] std::size_t Count() const noexcept { return count_; }
    [[nodiscard]] PhantomCore::ScrollViewComponent &View() const { return ui_kit::View(*view_); }
    [[nodiscard]] PhantomCore::Visual2DNode &Node() const { return *view_; }

  private:
    struct Slot
    {
        Row row;
        std::optional<std::size_t> entry;
    };

    PhantomCore::Borrowed<const UiTheme> theme_;
    const std::string name_;
    const float rowHeight_;
    const MakeRow make_;
    // Nodes of the parent's Canvas, which owns them.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> view_, bar_;
    std::vector<Slot> slots_;
    std::size_t count_{};
    // The view's revision the rows were given their entries for; none after the entries changed.
    std::optional<std::uint64_t> followed_;
};
