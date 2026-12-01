#include "Taiko/TaikoModeOptions.h"

std::vector<ModeOptionDefinition> TaikoOptionDefinitions()
{
    // Label "Max strokes", range text "Keys per column", the afterimage icon and "Stroke" on record tooltips.
    return {{std::string(TaikoMaxStrokesKey), "maxStrokes", "Records.stroke", L"Options.MaxStrokes", "max strokes",
             TaikoMinimumStrokes, TaikoMaximumStrokes, TaikoDefaultStrokes}};
}

int TaikoMaxStrokes(const PlayOptions &options)
{
    return options.modeOptions.Find(TaikoMaxStrokesKey).value_or(TaikoDefaultStrokes);
}

void SetTaikoMaxStrokes(PlayOptions &options, const int count)
{
    options.modeOptions.Set(TaikoMaxStrokesKey, count);
}
