#include "Taiko/TaikoModeOptions.h"

std::vector<ModeOptionDefinition> TaikoOptionDefinitions()
{
    // Label "Max Stroke", the afterimage icon and "Stroke" on record tooltips.
    return {{std::string(TaikoMaxStrokesKey), "maxStrokes", "Records.stroke", L"Options.MaxStrokes", "max strokes",
             TaikoMinimumStrokes, TaikoMaximumStrokes, TaikoDefaultStrokes}};
}

int TaikoMaxStrokes(const PlayOptionValues &options)
{
    return options.modeOptions.Find(TaikoMaxStrokesKey).value_or(TaikoDefaultStrokes);
}

void SetTaikoMaxStrokes(PlayOptionValues &options, const int count)
{
    options.modeOptions.Set(TaikoMaxStrokesKey, count);
}
