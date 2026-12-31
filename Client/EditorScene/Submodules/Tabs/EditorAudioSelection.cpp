#include "../EditorTime.h"
#include "EditorAudioTab.h"
#include <algorithm>
#include <string>

using namespace PhantomCore;

using namespace editor_ui;

void EditorAudioTab::InitializeAudioSelection()
{
    for (std::size_t index = 0; index < audioSelectionNodes_.size(); ++index)
    {
        // Bounds follow the frame in ReloadSize.
        auto &track = node->CreateChild("Audio.Selection." + std::to_string(index));
        track.SetZIndex(2);
        track.AddComponent<RectangleCollider2DComponent>();
        // A drag across the tracks needs every press, move and release, which the engine hands only to a pointer
        // handler (an Action carries a click, not a drag). The handler borrows this tab; EditorView's Canvas, and
        // so the handler, goes before the tabs, and Debug checks it.
        track.AddComponent<PointerReceiverComponent>(
            [tab = PhantomCore::Borrowed<EditorAudioTab>(*this)](Visual2DNode &target, const PointerEvent &event,
                                                                 std::vector<Action> &)
            { tab->UpdateAudioSelection(target, event); });
        audioSelectionNodes_[index] = track;
    }
}

void EditorAudioTab::UpdateAudioSelection(Visual2DNode &target, const PointerEvent &event)
{
    if (!shown_ || view_->BuildFailed())
        return;
    const bool press = event.Type() == PointerEventType::Press && event.Button() == PointerButton::Left;
    const bool release = event.Type() == PointerEventType::Release && event.Button() == PointerButton::Left;
    const bool drag = event.Type() == PointerEventType::Move && target.IsPressed();
    if (!press && !release && !drag)
        return;
    if (press)
        selectionDrag_.reset();
    else if (!selectionDrag_)
        return;
    // Keep the coordinate mapping stable until release, even during playback.
    const double viewBegin =
        press ? state_->TimeMilliseconds() / 1000.0 - state_->AudioWindow() * .25 : selectionDrag_->viewBegin;
    const double viewWindow = press ? state_->AudioWindow() : selectionDrag_->viewWindow;
    const double fraction =
        std::clamp(static_cast<double>(event.localPosition.x) / std::max(1.0F, audioTracks_[0].width), 0.0, 1.0);
    const auto time = Microseconds((viewBegin + viewWindow * fraction) * 1000.0);
    if (press)
        selectionDrag_ = SelectionDrag{time, viewBegin, viewWindow};
    state_->SelectAudioRange(selectionDrag_->anchor, time);
    if (release)
        selectionDrag_.reset();
}

void EditorAudioTab::DrawAudioSelection(const double begin)
{
    const auto waveform = audioTracks_[0];
    const Rect line{waveform.x, waveform.y + waveform.height + 8, waveform.width, 20};
    const auto &selection = state_->SelectedAudioRange();
    if (!selection)
    {
        Label(line, std::wstring(texts_->Get("Editor.audioSelectionHelp")), {12, ui_colors::theme::Caption, TextAlignment::Leading, 600});
        return;
    }
    const double firstMs = selection->begin.count() / 1000.0;
    const double lastMs = selection->end.count() / 1000.0;
    Label(line, texts_->Format("Editor.audioSelectionFormat", firstMs, lastMs, lastMs - firstMs),
          {12, ui_colors::theme::InkSoft, TextAlignment::Leading, 700});
    const double first = (firstMs / 1000.0 - begin) / state_->AudioWindow();
    const double last = (lastMs / 1000.0 - begin) / state_->AudioWindow();
    if (last < 0 || first > 1)
        return;
    const float left = static_cast<float>(std::clamp(first, 0.0, 1.0)) * waveform.width;
    const float right = static_cast<float>(std::clamp(last, 0.0, 1.0)) * waveform.width;
    const Color fill{Blue.red, Blue.green, Blue.blue, .24F};
    Box({waveform.x + left, waveform.y, right - left, waveform.height}, fill);
    Box({waveform.x + std::min(left, waveform.width - 1), waveform.y, 1, waveform.height}, Blue);
    Box({std::min(waveform.x + right, waveform.x + waveform.width - 1), waveform.y, 1, waveform.height}, Blue);
    for (std::size_t track = 0; track < audioOverlays_.size(); ++track)
    {
        auto *overlay = audioOverlays_[track].Get();
        const float trackHeight = audioTracks_[track + 1].height;
        overlay->AddRectangle({left, 0, right - left, trackHeight}, fill, 0);
        overlay->AddRectangle({std::min(left, waveform.width - 1), 0, 1, trackHeight}, Blue, 0);
        overlay->AddRectangle({std::min(right, waveform.width - 1), 0, 1, trackHeight}, Blue, 0);
    }
}
