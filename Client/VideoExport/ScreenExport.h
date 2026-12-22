#pragma once

#include "PhantomCore.h"
#include "Presentation/ToastStack.h"
#include "Presentation/UiAlert.h"
#include "VideoExport/ReplayExport.h"

#include <memory>
#include <optional>

// The MP4 a screen makes, one at a time: a corner toast tells how it ended, and the question before the screen is left
// while it is made. The result screen and song select each own one.
class ScreenExport final
{
  public:
    // visuals, texts, skin, theme: the game client's, which outlive every Scene. toasts: the game client's; null in
    // tests and where nothing is exported.
    ScreenExport(PhantomCore::ScreenVisual2DManager &visuals, const TextCatalog &texts, const SkinSetSelection &skin,
                 const UiTheme &theme, PhantomCore::Borrowed<ToastStack> toasts);

    // services: the engine's, until Shutdown.
    void Initialize(const PhantomCore::EngineServices &services) noexcept;
    void Shutdown() noexcept;
    void OnResize() noexcept { alertInput_.InvalidateHitTest(); }

    // Does nothing while one is made or without the engine's off-screen drawing (tests without a GPU).
    void Start(const ReplayExport::Source &source, std::unique_ptr<IExportedPlay> play);
    // Works on the export for this frame.
    void Update();
    // Cancels it and removes the unfinished file; nothing is asked any more.
    void Stop();
    // 0..1 while an MP4 is made; nothing otherwise.
    [[nodiscard]] std::optional<double> Progress() const noexcept;
    [[nodiscard]] bool Running() const noexcept { return export_ != nullptr; }

    // Asks whether to leave (Stay or Leave) above the screen, which takes no input meanwhile.
    void Ask();
    [[nodiscard]] bool Asking() const noexcept { return alert_.has_value(); }
    // Gives the question this frame's input: whether to leave, once it is answered.
    [[nodiscard]] std::optional<bool> Answer(const PhantomCore::InputState &input);
    void CloseQuestion() noexcept;

  private:
    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    PhantomCore::Borrowed<const TextCatalog> texts_;
    PhantomCore::Borrowed<const SkinSetSelection> skin_;
    PhantomCore::Borrowed<const UiTheme> theme_;
    PhantomCore::Borrowed<ToastStack> toasts_;
    PhantomCore::Borrowed<const PhantomCore::EngineServices> services_; // From Initialize until Shutdown.
    std::unique_ptr<ReplayExport> export_;
    // The question on its own Canvas; both exist only while it is asked.
    PhantomCore::ScreenCanvasHandle canvas_;
    std::optional<UiAlert> alert_;
    PhantomCore::Visual2DInputRouter alertInput_;
};
