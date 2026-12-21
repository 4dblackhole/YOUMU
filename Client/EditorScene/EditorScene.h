#pragma once
#include "App/OptionSettings.h"
#include "EditorLayoutSetting.h"
#include "App/SkinSetSelection.h"
#include "GameFlow/ChartLoadJob.h"
#include "Presentation/UiTheme.h"
#include "GameFlow/GameplayLaunchStore.h"
#include "PhantomCore.h"
#include "Submodules/EditorView.h"
#include "Submodules/EditorWorkspace.h"
#include "Texts/TextCatalog.h"

class AudioAnalysisWorker;

class EditorScene final : public PhantomCore::GameScene
{
  public:
    // request is read only here: the launch and its validated document are taken on construction.
    // analysis: the game client's audio analysis worker, skin and theme its skin selection and UI theme, options its
    // settings (the editor arrangement saves into them, EditorLayoutSetting), workers its chart workers (all outlive every Scene).
    // recordDatabase: the play records each save brings up to the saved chart (EditorWorkspace::UseRecords).
    EditorScene(PhantomCore::ScreenVisual2DManager &visuals,
                GameplayLaunchStore &request, AudioAnalysisWorker &analysis,
                TextCatalog &texts, const SkinSetSelection &skin, const UiTheme &theme,
                OptionSettings &options, ChartLoadWorkers &workers, std::filesystem::path recordDatabase);
    ~EditorScene() override;
    void Initialize(const PhantomCore::EngineServices &services) override;
    void Update(const PhantomCore::UpdateContext &context, PhantomCore::SceneManager &scenes) override;
    void Render(const PhantomCore::RenderContext &) override;
    void OnResize(std::uint32_t width, std::uint32_t height) override;
    void Shutdown() noexcept override;
    // The hidden stress route only (StressDriver) edits the document through the workspace the view shows.
    [[nodiscard]] EditorWorkspace &StressWorkspace() noexcept { return workspace_; }

  private:
    // Declared before the view, which borrows it for its whole life and so is destroyed first.
    EditorWorkspace workspace_;
    PhantomCore::Borrowed<AudioAnalysisWorker> analysis_;
    EditorView view_;
    // Volume changes saved while editing (Alt+wheel) reach the playback; it started with the launch request's.
    PhantomCore::Borrowed<OptionSettings> options_; // The game client's (see the constructor).
    // Takes the options the editor shows from Option.ini, and saves the editor arrangement when it changed.
    void SyncOptions();
    AudioVolumes appliedVolumes_;
    EditorLayoutSetting layout_;
};
