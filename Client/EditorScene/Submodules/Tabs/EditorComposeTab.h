#pragma once
#include "../EditorRevisions.h"
#include "Channels/AudioEffectsChannel.h"
#include "Channels/HitSoundsChannel.h"
#include "Channels/MusicChannel.h"
#include "Channels/NotesChannel.h"
#include "Channels/ScrollSpeedChannel.h"
#include "Channels/TimingChannel.h"
#include "Channels/VolumeChannel.h"
#include "Channels/ZonesChannel.h"
#include "EditorFormTab.h"
#include <array>
#include <optional>

// Compose: the tool row and the channel heads are engine controls (the tab's form and its heads form); the stage under
// them is drawn each build: the mode's tool strip, the ruler, the realtime channel rows, the mode's chart and the right
// panel. Each channel (Channels/) owns its head controls, its realtime row and its panel. A right press on a tool button
// with variants opens them as an engine popup menu.
class EditorComposeTab final : public EditorFormTab
{
  public:
    EditorComposeTab(EditorView &view, EditorWorkspace &state, TextCatalog &texts) noexcept
        : EditorFormTab(view, state, texts), notes_(view, state, texts), music_(view, state, texts),
          timing_(view, state, texts), scrollSpeed_(view, state, texts), volume_(view, state, texts),
          audioEffects_(view, state, texts), hitSounds_(view, state, texts), zones_(view, state, texts),
          channels_{&notes_, &music_, &timing_, &scrollSpeed_, &volume_, &audioEffects_, &hitSounds_, &zones_}
    {
    }
    // channels_ points into this tab's own members.
    EditorComposeTab(const EditorComposeTab &) = delete;
    EditorComposeTab &operator=(const EditorComposeTab &) = delete;
    [[nodiscard]] std::string_view CaptionKey() const noexcept override { return "Editor.tabs.0"; }
    void Initialize(PhantomCore::Visual2DNode &editorNode) override;
    void Shutdown() noexcept override;
    void Resize() override;
    void Show(bool current) override;
    void Build() override;
    [[nodiscard]] bool HasInspector() const noexcept override { return state_->Panel().has_value(); }
    void UpdateKeys(const PhantomCore::InputState &input) override;
    void Wheel(int direction, std::optional<PhantomCore::Point> point, bool control) override;
    bool UpdatePointer(const PhantomCore::InputState &input, PhantomCore::Point point) override;
    void Press(const PhantomCore::InputState &input, PhantomCore::Point point, bool doubleClick) override;
    [[nodiscard]] Answer Handle(const PhantomCore::Action &action, const EditorActionContext &context) override;

  private:
    // The tool row's controls and the heads, declared once (again after a skin change).
    void Declare();
    void DeclareTools();
    // The tool row: the view tabs, the Beat caption, division and field, and Line break; Preview hides all but the tabs.
    void ShowTools();
    void ShowLineBreak();
    void ShowHeads();
    // The tool row's and the heads' backgrounds and the mode's tool strip, drawn on the stage.
    void DrawToolRow();
    void DrawHeads();
    void DrawRuler();
    void DrawPanelHeader(std::wstring title);
    void DrawPanel();
    // The cursor's position at 1/1024-note steps, for the head values.
    [[nodiscard]] MusicalPosition HeadPosition() const;
    void OpenToolMenu(const EditorToolMenu &menu);
    void CloseToolMenu() noexcept;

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

    struct Tools
    {
        EditorForm::Id views, beatCaption, division, prefix, customDivision, lineBreak, menuAnchor;
    };
    Tools tools_{};
    // The heads shown only in Realtime: on their own node under the form's, owned by the Canvas from Initialize until
    // Shutdown.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> headsNode_;
    std::optional<EditorForm> heads_;
    EditorForm::Id rulerPosition_{};
    // The view tabs and Beat follow the view and the division; the captions the language; Line break the cursor's
    // measure; the heads the time, the document, the open panel and the spacing.
    EditorRevisionWatch toolsWatch_{EditorChange::Layout, EditorChange::Score};
    EditorRevisionWatch captionsWatch_{};
    EditorRevisionWatch lineBreakWatch_{EditorChange::Time, EditorChange::Document, EditorChange::Layout};
    EditorRevisionWatch headsWatch_{EditorChange::Time, EditorChange::Document, EditorChange::Layout,
                                    EditorChange::Score};
    // The open variant menu: its group and its overlay; a tab or panel change closes it.
    struct ToolMenu
    {
        std::size_t group{};
        PhantomCore::OverlayId overlay{};
    };
    std::optional<ToolMenu> toolMenu_;
    // The tool group a right press began over; its release over the same group opens the menu.
    std::optional<std::size_t> rightPressGroup_;
    EditorRevisionWatch toolMenuWatch_{EditorChange::Layout};
};
