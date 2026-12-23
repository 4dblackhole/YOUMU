#pragma once
#include "Model/Submodules/ChartTypes.h"

// The YMM format version the game reads and writes (FMT-01.23).
inline constexpr int YmmFormatVersion = 1;

struct MusicDocument
{
    std::filesystem::path sourcePath;
    std::filesystem::path audioFile; // The background sound; empty for a song without one.
    // The romanized line of each block of notations. Empty when nobody filled it in; see
    // NotationText for what a screen shows then.
    std::string romanizedName;
    std::vector<std::string> names;
    std::string romanizedArtist;
    std::vector<std::string> artists;
    // Each artist's role: the words after "Artist" in its key ("Vocal" for `Artist Vocal:`), in the order of artists.
    // Empty for a numbered key (`Artist 1:`) and for an artist past the end of this list (a document made in code).
    std::vector<std::string> artistRoles;
    std::vector<std::string> tags;

    friend bool operator==(const MusicDocument &, const MusicDocument &) = default;
};
