#include "EditorScene.h"
#include "Diagnostics/GameLog.h"
#include "GameFlow/YOUMUSceneIds.h"
#include <stdexcept>

using namespace PhantomCore;

EditorScene::EditorScene(ScreenVisual2DManager &visuals,
                         GameplayLaunchStore &request, AudioAnalysisWorker &analysis,
                         TextCatalog &texts, const SkinSetSelection &skin, const UiTheme &theme,
                         OptionSettings &options, ChartLoadWorkers &workers)
    : workspace_(skin, request.Snapshot(), nullptr, request.TakeValidatedDocument()), analysis_(analysis),
      view_(visuals, workspace_, texts, skin, theme, workers), options_(options),
      appliedVolumes_(workspace_.StartVolumes()), previewLiveSaved_(options.Values().editor.previewLive)
{
    view_.SetPreviewLive(previewLiveSaved_);
}
EditorScene::~EditorScene() = default;
void EditorScene::Initialize(const EngineServices &services)
{
    workspace_.Initialize();
    workspace_.InitializeAnalysis(*analysis_);
    workspace_.InitializePlayback(services.audio);
    view_.Initialize(services);
}
void EditorScene::Update(const UpdateContext &context, SceneManager &scenes)
{
    try
    {
        workspace_.UpdateAnalysis();
    }
    catch (const std::exception &error)
    {
        workspace_.SetStatus(error.what());
    }
    if (view_.Update(context))
    {
        static_cast<void>(scenes.ChangeScene(EditorSongSelectSceneId));
        return;
    }
    SyncOptions();
    workspace_.UpdatePlayback();
    view_.Advance(context.deltaSeconds);
}
void EditorScene::SyncOptions()
{
    const auto &values = options_->Values();
    if (values.volumes != appliedVolumes_)
    {
        appliedVolumes_ = values.volumes;
        workspace_.SetVolumes(appliedVolumes_);
    }
    view_.SetPlayLook({values.backgroundBrightness, values.keyBeamOpacity});
    if (view_.PreviewLive() == previewLiveSaved_)
        return;
    previewLiveSaved_ = view_.PreviewLive();
    auto candidate = values;
    candidate.editor.previewLive = previewLiveSaved_;
    // A switch that could not be saved still works until the editor closes; it is not tried again until turned.
    if (const auto error = options_->Save(candidate))
        game_log::Write("The Preview switch was not saved: " + *error);
}
void EditorScene::OnResize(std::uint32_t, std::uint32_t)
{
    view_.Resize();
}
void EditorScene::Shutdown() noexcept
{
    workspace_.Analysis().Stop();
    workspace_.ShutdownPlayback();
    view_.Shutdown();
}
void EditorScene::Render(const RenderContext &)
{
}
