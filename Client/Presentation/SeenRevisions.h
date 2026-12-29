#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>

// The revisions (numbers that only grow with each change) several things were last seen at.
template <std::size_t Count> class SeenRevisions final
{
  public:
    // Whether one of them changed since the last call.
    [[nodiscard]] bool TakeChanged(const std::array<std::uint64_t, Count> &now) noexcept
    {
        return std::exchange(seen_, now) != now;
    }

  private:
    std::array<std::uint64_t, Count> seen_{};
};
