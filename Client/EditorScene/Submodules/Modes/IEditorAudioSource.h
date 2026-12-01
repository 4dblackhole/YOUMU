#pragma once
#include "App/SkinSetSelection.h"
#include "Editing/IEditorDocument.h"
#include "GameFlow/GameplayLaunchRequest.h"
#include <map>
#include <optional>
#include <string>
#include <vector>

struct AudioMarker
{
    double seconds{};
    std::string sound;
};
struct AudioMarkerList
{
    std::vector<AudioMarker> markers;
    // Why the chart cannot give its markers yet (an option play would reject); there are then no markers.
    std::optional<std::string> error;
};

// Analysis depends only on immutable audio queries, not mode UI or Workspace.
class IEditorAudioSource
{
  public:
    virtual ~IEditorAudioSource() = default;
    // The skin supplies the mode's built-in hit sounds.
    virtual std::map<std::string, std::filesystem::path> AudioFiles(
        const IEditorDocument &, const GameplayLaunchRequest &, const SkinSetSelection &skin) const = 0;
    [[nodiscard]] virtual AudioMarkerList AudioMarkers(const IEditorDocument &) const = 0;
};
