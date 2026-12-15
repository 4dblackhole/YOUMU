#include "EditorScene.h"
#include "GameFlow/YOUMUSceneIds.h"
#include <stdexcept>

using namespace PhantomCore;

EditorScene::EditorScene(ScreenVisual2DManager &visuals,
                         GameplayLaunchStore &request, AudioAnalysisWorker &analysis,
                         TextCatalog &texts, const SkinSetSelection &skin, const UiTheme &theme,
                         OptionSettings &options)
    : workspace_(skin, request.Snapshot(), nullptr, request.TakeValidatedDocument()), analysis_(analysis),
      view_(visuals, workspace_, texts, skin, theme), options_(options), appliedVolumes_(workspace_.StartVolumes()),
      rowOrder_(options, texts)
{
    rowOrder_.Open(workspace_);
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
    if (options_->Values().volumes != appliedVolumes_)
    {
        appliedVolumes_ = options_->Values().volumes;
        workspace_.SetVolumes(appliedVolumes_);
    }
    workspace_.UpdatePlayback();
    rowOrder_.Save(workspace_);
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
