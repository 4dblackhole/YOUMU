#pragma once
#include "ComposeChannel.h"
#include <vector>

// A channel whose panel lists YME rows (automation commands or hit sound changes) above the effect form.
// The panel is the same for every such channel; the hooks below give each channel's kinds, list and bus row.
class EffectChannel : public ComposeChannel
{
  public:
    void DrawPanel(PhantomCore::Rect body) final;

  protected:
    using ComposeChannel::ComposeChannel;

    // The kinds the form edits here, in the order of the type buttons.
    [[nodiscard]] virtual std::vector<EditorEffectSelection> Kinds() const;
    // Whether the form's selection is one of this channel's kinds.
    [[nodiscard]] virtual bool Holds(const EditorEffectSelection &selection) const;
    // Whether an effect list row (commands, then hit sound changes) belongs to this channel.
    [[nodiscard]] virtual bool Lists(std::size_t row) const;
    // The list's second column: its width, its caption and a command's cell.
    [[nodiscard]] virtual float KindColumnWidth() const noexcept { return 104; }
    [[nodiscard]] virtual std::string_view KindColumnKey() const noexcept { return "Editor.type"; }
    [[nodiscard]] virtual std::wstring KindCell(const EffectCommand &command) const;
    // A row under the type buttons that picks the audio bus (DrawBusRow); none by default.
    [[nodiscard]] virtual bool ChoosesBus() const noexcept { return false; }
    virtual void DrawBusRow(PhantomCore::Rect row) { static_cast<void>(row); }

    [[nodiscard]] std::wstring EffectLabel(const EditorEffectSelection &) const;

  private:
    // Run from the panel's controls with the view's context (EditorActionContext).
    static void SelectEffectRow(const EditorActionContext &, std::size_t);
    static void SelectEffectType(EditorWorkspace &, const EditorEffectSelection &);
    void DrawExcludeChips(PhantomCore::Rect row);
    void DrawCurveRow(PhantomCore::Rect row);
};
