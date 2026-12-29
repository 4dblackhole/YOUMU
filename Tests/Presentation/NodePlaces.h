#pragma once
#include "PhantomCore.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Where the nodes of a tree stand, to tell a test when another one may be under a pointer that does not move. It
// compares the nodes themselves, so it also sees a change a screen forgot to report. A screen does not use it: looking
// at every node of a panel in every Update costs about half of the hit test it would save.
class NodePlaces final
{
  public:
    // Whether a node of root's tree was added, removed, moved, resized, shown, hidden, enabled or disabled since the
    // last call. except: a node whose subtree does not matter, because what is above it takes the pointer.
    [[nodiscard]] bool TakeChanged(const PhantomCore::Visual2DNode &root, const PhantomCore::Visual2DNode &except);
    // The name of the first node the last TakeChanged found changed; empty without one, or when nodes only went.
    [[nodiscard]] const std::string &ChangedNode() const noexcept { return changedNode_; }

  private:
    // What the hit test of a node reads, other than its components' own state.
    struct Place
    {
        PhantomCore::NodeId id{};
        // Its position, scale, rotation, size and clip.
        std::array<float, 14> bounds{};
        std::int32_t z{};
        bool clipped{};
        bool open{}; // Neither hidden nor disabled.
        [[nodiscard]] bool operator==(const Place &) const = default;
    };
    [[nodiscard]] static Place PlaceOf(const PhantomCore::Visual2DNode &node);
    // Compares node and the nodes under it, other than except, with the places from index on and keeps the new ones;
    // index moves past them. Returns whether one differs.
    [[nodiscard]] bool Follow(const PhantomCore::Visual2DNode &node, const PhantomCore::Visual2DNode &except,
                              std::size_t &index);

    // In the order of the tree; the capacity stays, so an unchanged tree allocates nothing.
    std::vector<Place> places_;
    std::string changedNode_;
};
