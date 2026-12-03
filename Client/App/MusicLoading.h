#pragma once
#include <array>
#include <cstdint>
#include <string_view>

// How a song's music is loaded (user decision 12-03): decoded whole before it plays, or in two blocks that change
// places, of which the next one is decoded slowly while the other plays. Only the blocks take memory.
enum class MusicLoading : std::uint8_t
{
    WholeFile,
    DoubleBuffer,
};

// What Option.ini calls each, in the options list's order.
struct MusicLoadingChoice
{
    MusicLoading value;
    std::string_view name;
};
inline constexpr std::array<MusicLoadingChoice, 2> MusicLoadingChoices{
    MusicLoadingChoice{MusicLoading::WholeFile, "whole"}, MusicLoadingChoice{MusicLoading::DoubleBuffer, "double"}};
