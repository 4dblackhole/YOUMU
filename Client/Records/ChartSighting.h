#pragma once
#include <filesystem>
#include <string>

// A pattern's files as someone just read them: its path and their chart version (Catalog/ChartHash.h ChartVersionOf),
// empty when they could not be hashed. Records and local offsets belong to the version, so a chart is found again in
// another folder; the path tells which chart an edited file was before (DATA-01.15, TIME-01.9).
struct ChartSighting
{
    std::filesystem::path pattern;
    std::string version;
    friend bool operator==(const ChartSighting &, const ChartSighting &) = default;
};
