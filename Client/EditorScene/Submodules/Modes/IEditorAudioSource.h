#pragma once
#include "App/SkinSetSelection.h"
#include "Editing/IEditorDocument.h"
#include "EditorScene/Submodules/EditorMessage.h"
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
    std::optional<EditorMessage> error;
};
struct AudioFileList
{
    // Sound ID -> file to analyse.
    std::map<std::string, std::filesystem::path> files;
    // Why the song's sounds cannot be listed (its YMM does not parse); there are then no files.
    std::optional<EditorMessage> error;
};

// Analysis depends only on immutable audio queries, not mode UI or Workspace.
class IEditorAudioSource
{
  public:
    virtual ~IEditorAudioSource() = default;
    // The skin supplies the mode's built-in hit sounds.
    [[nodiscard]] virtual AudioFileList AudioFiles(const IEditorDocument &, const GameplayLaunchRequest &,
                                                   const SkinSetSelection &skin) const = 0;
    [[nodiscard]] virtual AudioMarkerList AudioMarkers(const IEditorDocument &) const = 0;
};
