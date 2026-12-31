#include "EditorScene.h"
#include "GameFlow/YOUMUSceneIds.h"

using namespace PhantomCore;

EditorScene::EditorScene(ScreenVisual2DManager &visuals,
                         GameplayLaunchStore &request, AudioAnalysisWorker &analysis,
                         TextCatalog &texts, const SkinSetSelection &skin, const UiTheme &theme,
                         OptionSettings &options, ChartLoadWorkers &workers, std::filesystem::path recordDatabase)
    : workspace_(skin, request.Snapshot(), nullptr, request.TakeValidatedDocument()), analysis_(analysis),
      view_(visuals, workspace_, texts, skin, theme, workers), options_(options),
      appliedVolumes_(workspace_.StartVolumes()), layout_(options, texts)
{
    workspace_.SetNotation(options.Values().notation);
    workspace_.UseRecords(std::move(recordDatabase));
    layout_.Open(workspace_, view_);
}
EditorScene::~EditorScene() = default;
void EditorScene::Initialize(const EngineServices &services)
{
    workspace_.Initialize();
    workspace_.InitializeAnalysis(*analysis_);
    workspace_.InitializePlayback(*services.audio);
    view_.Initialize(services);
}
void EditorScene::Update(const UpdateContext &context, SceneManager &scenes)
{
    workspace_.UpdateAnalysis();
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
    workspace_.SetNotation(values.notation);
    layout_.Save(workspace_, view_);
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
