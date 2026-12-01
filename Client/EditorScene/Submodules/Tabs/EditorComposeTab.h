#pragma once
#include "Channels/AudioEffectsChannel.h"
#include "Channels/HitSoundsChannel.h"
#include "Channels/MusicChannel.h"
#include "Channels/NotesChannel.h"
#include "Channels/ScrollSpeedChannel.h"
#include "Channels/TimingChannel.h"
#include "Channels/VolumeChannel.h"
#include "Channels/ZonesChannel.h"
#include "EditorTabBase.h"
#include <array>

// Compose: tool row, channel heads, ruler, the mode's chart, realtime channels and the right panel.
// Each channel (Channels/) draws its own head value, realtime row and panel.
class EditorComposeTab final : public EditorTabBase
{
  public:
    EditorComposeTab(EditorView &view, EditorWorkspace &state, TextCatalog &texts) noexcept
        : EditorTabBase(view, state, texts), notes_(view, state, texts), music_(view, state, texts),
          timing_(view, state, texts), scrollSpeed_(view, state, texts), volume_(view, state, texts),
          audioEffects_(view, state, texts), hitSounds_(view, state, texts), zones_(view, state, texts),
          channels_{&notes_, &music_, &timing_, &scrollSpeed_, &volume_, &audioEffects_, &hitSounds_, &zones_}
    {
    }
    // channels_ points into this tab's own members.
    EditorComposeTab(const EditorComposeTab &) = delete;
    EditorComposeTab &operator=(const EditorComposeTab &) = delete;
    [[nodiscard]] std::string_view CaptionKey() const noexcept override { return "Editor.tabs.0"; }
    void Build() override;
    [[nodiscard]] bool HasInspector() const noexcept override { return state_.Panel().has_value(); }
    void UpdateKeys(const PhantomCore::InputState &input) override;
    void Wheel(int direction, std::optional<PhantomCore::Point> point, bool control) override;
    bool UpdatePointer(const PhantomCore::InputState &input, PhantomCore::Point point) override;
    void Press(const PhantomCore::InputState &input, PhantomCore::Point point, bool doubleClick) override;

  private:
    void DrawToolRow();
    void DrawBeatControl();
    void DrawLineBreakToggle();
    void DrawHeads();
    void DrawRuler();
    void DrawPanelHeader(std::wstring title);
    void DrawPanel();
    // Steps the realtime spacing; the spacing buttons run it with their context's workspace.
    static void StepSpacing(EditorWorkspace &state, int direction);
    // The cursor's position at 1/1024-note steps, for the head values.
    [[nodiscard]] MusicalPosition HeadPosition() const;

    // Realtime channels under the lane, negative-delay cuts and the dragged beat range (EditorComposeChannels).
    void DrawChannels();
    void DrawCutsAndRange();

    NotesChannel notes_;
    MusicChannel music_;
    TimingChannel timing_;
    ScrollSpeedChannel scrollSpeed_;
    VolumeChannel volume_;
    AudioEffectsChannel audioEffects_;
    HitSoundsChannel hitSounds_;
    ZonesChannel zones_;
    // The channels above in editor_layout::Channel order (borrowed from this tab's own members).
    const std::array<IComposeChannel *, editor_layout::ChannelCount> channels_;
};
