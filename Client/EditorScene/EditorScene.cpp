#include "EditorScene.h"
#include "GameFlow/YOUMUSceneIds.h"
#include "Submodules/EditorView.h"
#include "Submodules/EditorWorkspace.h"
#include <stdexcept>

using namespace PhantomCore;

EditorScene::EditorScene(ScreenVisual2DManager &visuals,
                         std::shared_ptr<GameplayLaunchStore> request, AudioAnalysisWorker &analysis,
                         TextCatalog &texts, const SkinSetSelection &skin, const UiFonts &fonts,
                         const OptionSettings *options)
    : analysis_(analysis), options_(options)
{
    if (!request)
        throw std::invalid_argument("Editor requires a launch store.");
    workspace_ =
        std::make_unique<EditorWorkspace>(skin, request->Snapshot(), nullptr, request->TakeValidatedDocument());
    appliedVolumes_ = workspace_->StartVolumes();
    view_ = std::make_unique<EditorView>(visuals, *workspace_, texts, skin, fonts);
}
EditorScene::~EditorScene() = default;
void EditorScene::Initialize(const EngineServices &services)
{
    workspace_->Initialize();
    workspace_->InitializeAnalysis(analysis_);
    workspace_->InitializePlayback(services.audio);
    view_->Initialize(services);
}
void EditorScene::Update(const UpdateContext &context, SceneManager &scenes)
{
    try
    {
        workspace_->UpdateAnalysis();
    }
    catch (const std::exception &error)
    {
        workspace_->SetStatus(error.what());
    }
    if (view_->Update(context))
    {
        static_cast<void>(scenes.ChangeScene(EditorSongSelectSceneId));
        return;
    }
    const bool volumesChanged = options_ != nullptr && options_->Values().volumes != appliedVolumes_;
    if (volumesChanged)
    {
        appliedVolumes_ = options_->Values().volumes;
        workspace_->SetVolumes(appliedVolumes_);
    }
    workspace_->UpdatePlayback();
}
void EditorScene::OnResize(std::uint32_t width, std::uint32_t height)
{
    view_->Resize(width, height);
}
void EditorScene::Shutdown() noexcept
{
    if (!workspace_) return;
    workspace_->Analysis().Stop();
    workspace_->ShutdownPlayback();
    view_->Shutdown();
}
void EditorScene::Render(const RenderContext &)
{
}
