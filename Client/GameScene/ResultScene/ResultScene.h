#pragma once
#include "PhantomCore.h"
#include "IResultRetry.h"
#include "Mode/Results/IPlayResult.h"
#include "Presentation/UiAlert.h"
#include "Presentation/UiErrorLine.h"
#include "Submodules/IResultView.h"
#include "Texts/TextCatalog.h"
#include <filesystem>
#include <functional>
#include <memory>
#include <future>
class IResultView;
class ResultScene final : public PhantomCore::GameScene
{
  public:
    // skin: the game client's selection, which outlives every Scene.
    ResultScene(std::unique_ptr<IPlayResult> result, PhantomCore::ScreenVisual2DManager &visuals,
                const TextCatalog &texts, const SkinSetSelection &skin, ResultViewContext context = {},
                std::unique_ptr<IResultRetry> retry = {});
    ~ResultScene() override;
    void Initialize(const PhantomCore::EngineServices &services) override;
    void BeginScene() override;
    void EndScene() noexcept override;
    void Update(const PhantomCore::UpdateContext &context, PhantomCore::SceneManager &scenes) override;
    void Render(const PhantomCore::RenderContext &context) override;
    void OnResize(std::uint32_t width, std::uint32_t height) override;
    void Shutdown() noexcept override;
    // The record failure alert, for regression tests.
    [[nodiscard]] const UiAlert &RecordAlert() const noexcept
    {
        return recordAlert_;
    }
    // The line that says why a Retry did not start, for regression tests.
    [[nodiscard]] const UiErrorLine &RetryError() const noexcept
    {
        return retryError_;
    }

  private:
    void StartRecordWrite();
    void PollRecordWrite();
    void UpdateRecordStatus();
    void UpdateRecordAlert(const PhantomCore::InputState &input);
    // True while the Retry loads or after it requested the play Scene; this Update then ends.
    [[nodiscard]] bool AdvanceRetry(PhantomCore::SceneManager &scenes, double deltaSeconds);

    // The view observes immutable data owned by this Scene. It is destroyed first.
    std::unique_ptr<IPlayResult> result_;
    std::unique_ptr<IResultView> view_;
    std::unique_ptr<IResultRetry> retry_;
    bool retrying_{};
    std::future<std::string> recordWrite_;
    PhantomCore::ScreenVisual2DManager &visuals_;
    const TextCatalog &texts_;
    PhantomCore::ScreenCanvasHandle recordStatusCanvas_;
    PhantomCore::Visual2DNode *recordStatus_{}; // recordStatusCanvas_'s; Shutdown forgets it before releasing it.
    std::filesystem::path recordPath_;
    std::string recordError_;
    // A failed save asks on the record status Canvas, above the result, until it is answered.
    UiAlert recordAlert_;
    PhantomCore::Visual2DInputRouter recordAlertInput_;
    UiErrorLine retryError_;
    std::uint32_t width_{1280}, height_{720};
};
