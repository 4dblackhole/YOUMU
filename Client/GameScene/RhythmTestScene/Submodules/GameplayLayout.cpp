#include "GameplayPresenter.h"
#include "Presentation/SkinVisualComponent.h"
#include "Presentation/Gameplay/GameplaySupport.h"
#include "Presentation/BackgroundLayout.h"
#include "Presentation/AccuracyText.h"
#include "Presentation/UiColors.h"
#include "Presentation/UiFonts.h"
#include <algorithm>
#include <string>
#include <utility>

using namespace PhantomCore;

void GameplayPresenter::ConfigureBackgroundBrightness(const int percent)
{
    backgroundBrightness_ = static_cast<float>(std::clamp(percent, 0, 100)) / 100.0F;
    ApplyBackgroundBrightness();
}

void GameplayPresenter::ApplyBackgroundBrightness()
{
    if (!nodes_)
        return;
    // A tint keeps the chart image; a whole style would reset it.
    RequireComponent<SpriteVisualComponent>(*nodes_->background)
        .SetTint(ChartBackgroundTint(static_cast<bool>(backgroundImage_), backgroundBrightness_));
}

GameplayPresenter::Nodes GameplayPresenter::CreateNodes(Visual2DCanvas &canvas)
{
    auto &root = canvas.Root();
    // UpdateBackgroundLayout sizes both for the screen.
    auto &backdrop = CreateChartBackdrop(root, "Backdrop");
    auto &background = CreatePanel(root, CenteredScreenRect({CanvasReferenceWidth, CanvasReferenceHeight}),
                                   "Background");
    progressView_.Initialize(*screenVisuals_, *skin_, *fonts_, root, *session_);
    hpView_.Initialize(*screenVisuals_, *skin_, root);

    // Accuracy is fixed in the top-right panel, a number without a label.
    auto &accuracy = CreateLabel(root, {}, std::wstring(EmptyAccuracyText), "Hud.Accuracy");
    shownAccuracy_.reset();
    accuracy.SetZIndex(5);
    auto &accuracyText = RequireComponent<TextVisualComponent>(accuracy);
    auto accuracyFace = fonts_->Number(800);
    accuracyText.SetFont(std::move(accuracyFace.font));
    accuracyText.SetFontWeight(accuracyFace.weight);
    accuracyText.SetFontSize(20.0F);
    accuracyText.SetTextColor(ui_colors::theme::Ink);
    accuracyText.SetHorizontalAlignment(TextAlignment::Trailing);

    Visual2DNode *debugLabel{};
#if defined(_DEBUG)
    debugLabel = &CreateLabel(
        root, {-CanvasReferenceWidth * 0.5F + 12.0F, 160.0F, CanvasReferenceWidth - 24.0F, 160.0F},
        L"", "Debug.NoteState");
    debugLabel->SetZIndex(30);
    auto &debugText = RequireComponent<TextVisualComponent>(*debugLabel);
    texts_->ApplyFont(debugText);
    debugText.SetFontSize(16.0F);
    debugText.SetTextColor({0.12F, 0.16F, 0.24F, 1.0F});
#endif

    return {canvas, backdrop, background, accuracy, Borrowed<Visual2DNode>(debugLabel)};
}

void GameplayPresenter::SetBackgroundImage(const ImageHandle image, const std::optional<Size> size)
{
    backgroundImage_ = image;
    backgroundSize_ = image ? size : std::nullopt;
    if (!nodes_)
        return;
    RequireComponent<SpriteVisualComponent>(*nodes_->background).SetImage(backgroundImage_);
    ApplyBackgroundBrightness();
    UpdateBackgroundLayout();
}

void GameplayPresenter::UpdateBackgroundLayout()
{
    // backgroundSize_ is none without an image, so the plain sky panel fills the screen without the offset.
    LayoutChartBackground(*nodes_->backdrop, *nodes_->background, {{nodes_->canvas->LogicalSize().width,
                                                                    CanvasReferenceHeight}},
                          backgroundSize_, backgroundOffset_);
}

void GameplayPresenter::CreatePresentation(Visual2DCanvas &canvas)
{
    nodes_.emplace(CreateNodes(canvas));
    if (backgroundImage_)
        RequireComponent<SpriteVisualComponent>(*nodes_->background).SetImage(backgroundImage_);
    ApplyBackgroundBrightness();
    gear_.Initialize(*screenVisuals_, *texts_, canvas, canvas.Root());
    JudgeLevel level;
    const auto lanes = session_->Gear().Lanes();
    if (!lanes.empty() && !lanes.front().Notes().empty())
        level = lanes.front().Notes().front().Profile().Level();
    // Keep the guide fixed for this play session. In particular, do not use
    // the current note's padded syncopation range to resize the HUD mid-play.
    const AccuracyRange baseRange{"Hud.Default", level};
    judgementView_.Initialize(*screenVisuals_, canvas, gear_.JudgementCircle(), baseRange, *texts_);
    statisticsView_.Initialize(*screenVisuals_, *skin_, *fonts_, canvas.Root(), *texts_);
    UpdatePresentationLayout();
}

void GameplayPresenter::UpdatePresentationLayout()
{
    if (!nodes_)
        return;
    const float logicalWidth = nodes_->canvas->LogicalSize().width;
    if (nodes_->noteDebugLabel != nullptr)
        nodes_->noteDebugLabel->SetBounds(
            {-logicalWidth * 0.5F + 12.0F, 160.0F, std::max(logicalWidth - 24.0F, 1.0F), 160.0F});
    gear_.SetLayout(logicalWidth, nodes_->canvas->PixelScale());

    UpdateBackgroundLayout();
    // The progress strip spans the bottom edge of the screen.
    progressView_.SetLayout(
        {-logicalWidth * 0.5F, -CanvasReferenceHeight * 0.5F, std::max(logicalWidth, 1.0F), progressView_.Height()});
    // The timing guide is centred on the screen below the gear, whose bottom is the screen's centre line.
    judgementView_.SetGuidePlacement(0.0F);
    hpView_.SetLayout(logicalWidth, gear_.BandHeight());
    statisticsView_.SetLayout(logicalWidth);
    nodes_->accuracyIndicator->SetBounds(statisticsView_.AccuracyBounds());
}
