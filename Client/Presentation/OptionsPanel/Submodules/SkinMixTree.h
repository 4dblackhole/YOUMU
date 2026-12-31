#pragma once
#include "Presentation/RowPool.h"
#include "SkinMixModel.h"

#include <cstddef>
#include <optional>
#include <vector>

// The left side of the window that mixes skins: the tree of places with the skin each one shows. It owns which places
// are folded; the chosen place is the model's.
class SkinMixTree final
{
  public:
    // body: the window's node, whose Canvas goes after the tree. model outlives it.
    SkinMixTree(OptionsContext &context, const SkinMixModel &model, PhantomCore::Visual2DNode &body);

    // bounds are the body's own.
    void SetBounds(PhantomCore::Rect bounds);
    // The names, the skins or the chosen place changed: Follow fills every row again.
    void ShowAgain() noexcept { rows_.ShowAgain(); }
    // Fills the rows that came into view.
    void Follow();

    // The place whose row this is.
    [[nodiscard]] std::optional<std::size_t> PlaceAt(PhantomCore::NodeId node);
    // Folds or unfolds the place whose arrow this is; false when it is none.
    bool ToggleFold(PhantomCore::NodeId node);

  private:
    using Node = PhantomCore::Borrowed<PhantomCore::Visual2DNode>;
    struct Row
    {
        Node box, fold, foldIcon, name, dot, skin;
    };

    [[nodiscard]] Row MakeRow(PhantomCore::Visual2DNode &box);
    void Show(const Row &row, std::size_t place);
    void ListPlaces();
    void AddPlaces(std::size_t place);

    PhantomCore::Borrowed<OptionsContext> context_;
    PhantomCore::Borrowed<const SkinMixModel> model_;
    Node frame_; // The body's.
    RowPool<Row> rows_;
    std::vector<bool> open_;          // The places that show what is below them.
    std::vector<std::size_t> listed_; // The places in the rows, from top to bottom.
};
