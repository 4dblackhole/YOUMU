#include "../../EditorSupport.h"
#include "TaikoEditorMode.h"
#include "Texts/EditorScene/Taiko/TaikoEditorTexts.h"
#include <algorithm>
using namespace editor_ui;

#include "App/AssetPaths.h"
#include "Presentation/ModePresentation.h"
#include "Taiko/Submodules/TaikoAudioPreview.h"
#include "Taiko/Submodules/TaikoChartAudio.h"

AudioFileList TaikoEditorMode::AudioFiles(const IEditorDocument &document, const GameplayLaunchRequest &,
                                          const SkinSetSelection &skin) const
{
    // The song's YMM as the editor holds it (opened with the chart, edited in Metadata).
    const auto &music = document.Music();
    if (!music)
        return {{}, EditorMessage::Keyed("Editor.errors.analysisMetadata")};
    std::map<std::string, std::filesystem::path> files;
    // A song without a background sound is edited by its notes' sounds alone.
    const auto audio = music->sourcePath.parent_path() / music->audioFile;
    std::error_code error;
    const bool named = !music->audioFile.empty();
    if (named && std::filesystem::is_regular_file(audio, error))
        files["Music"] = audio;
    for (const auto &[id, file] : std::array<std::pair<const char *, const wchar_t *>, 4>{
             {{DonHit, L"don.wav"},
              {KatHit, L"kat.wav"},
              {BigDonFirstHit, L"bigdon.wav"},
              {BigKatFirstHit, L"bigkat.wav"}}})
        files[id] = ModeHitSound(skin, TaikoPresentation.hitSoundFolder, file);
    for (const auto &[id, path] : document.Effects().hitSounds)
        files[ChartSoundId(id)] = document.Effects().sourcePath.parent_path() / path;
    return {std::move(files), std::nullopt};
}

AudioMarkerList TaikoEditorMode::AudioMarkers(const IEditorDocument &document) const
{
    auto preview =
        BuildTaikoAudioPreview(document.Pattern(), document.Effects(), document.Timeline(), document.Notes());
    if (preview.error)
        return {{}, EditorMessage::Literal(std::move(*preview.error))};
    std::vector<AudioMarker> markers;
    for (const auto &cue : preview.cues)
        markers.push_back({cue.time.count() / 1e6, cue.sound});
    return {std::move(markers), std::nullopt};
}

std::vector<EditorSoundChoice> TaikoEditorMode::SoundChoices(const TextCatalog &catalog) const
{
    const auto &text = TaikoEditor(catalog);
    return {{1, std::wstring(text.don), std::wstring(text.donSound)},
            {2, std::wstring(text.kat), std::wstring(text.katSound)}};
}
std::wstring_view TaikoEditorMode::SoundEffectHelp(const TextCatalog &catalog) const
{
    return TaikoEditor(catalog).effectsHelp;
}
