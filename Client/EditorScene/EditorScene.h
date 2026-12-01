#pragma once
#include "App/OptionSettings.h"
#include "App/SkinSetSelection.h"
#include "Presentation/UiFonts.h"
#include "GameFlow/GameplayLaunchStore.h"
#include "PhantomCore.h"
#include "Texts/TextCatalog.h"
#include <memory>

class AudioAnalysisWorker;
class EditorWorkspace;
class EditorView;

class EditorScene final : public PhantomCore::GameScene
{
  public:
    // analysis: the game client's audio analysis worker, skin and fonts its skin selection and fonts (all outlive
    // every Scene).
    EditorScene(PhantomCore::ScreenVisual2DManager &visuals,
                std::shared_ptr<GameplayLaunchStore> request, AudioAnalysisWorker &analysis,
                TextCatalog &texts, const SkinSetSelection &skin, const UiFonts &fonts,
                const OptionSettings *options = nullptr);
    ~EditorScene() override;
    void Initialize(const PhantomCore::EngineServices &services) override;
    void Update(const PhantomCore::UpdateContext &context, PhantomCore::SceneManager &scenes) override;
    void Render(const PhantomCore::RenderContext &) override;
    void OnResize(std::uint32_t width, std::uint32_t height) override;
    void Shutdown() noexcept override;
    // The hidden stress route only (StressDriver) edits the document through the workspace the view shows.
    [[nodiscard]] EditorWorkspace *StressWorkspace() noexcept { return workspace_.get(); }

  private:
    std::unique_ptr<EditorWorkspace> workspace_;
    AudioAnalysisWorker &analysis_;
    std::unique_ptr<EditorView> view_;
    // Volume changes saved while editing (Alt+wheel) reach the playback; it started with the launch request's.
    // The game client's settings (outlive every Scene); none without a settings owner. Never re-pointed.
    const OptionSettings *const options_;
    AudioVolumes appliedVolumes_;
};
