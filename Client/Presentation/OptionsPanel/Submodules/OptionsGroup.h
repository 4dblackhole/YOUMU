#pragma once
#include "App/OptionSettings.h"
#include "App/SkinSetSelection.h"
#include "Presentation/UiTheme.h"
#include "PhantomCore.h"
#include "Texts/TextCatalog.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

// The footer notice's state, shared by every group: a failure replaces the groups' notices.
enum class OptionsStatus
{
    None,
    SaveFailed,
    AudioFailed,
    WindowFailed,
    InvalidInput
};

// What a group's pointer handling did with this frame: nothing (the panel goes on), a slider drag in
// progress (the panel stops and reports only its keyboard use), or a drag that consumed the frame.
enum class OptionsPointer
{
    Free,
    Sliding,
    Consumed
};

class OptionsGroup;

// What the options panel lends its groups: the shared services, the layout cursor of the body being
// built, saving and the footer notice, and the panel-wide edit rules (one keyboard edit, one open drop-down).
class OptionsContext
{
  public:
    virtual ~OptionsContext() = default;

    [[nodiscard]] virtual TextCatalog &Texts() const noexcept = 0;
    [[nodiscard]] virtual OptionSettings &Settings() const noexcept = 0;
    // The skin selection the game client owns; the Skin group changes it.
    [[nodiscard]] virtual SkinSetSelection &Skin() const noexcept = 0;
    // The fonts the game client owns, lent through the panel; they outlive it.
    [[nodiscard]] virtual const UiFonts &Fonts() const noexcept = 0;
    // The control looks (drop-downs).
    [[nodiscard]] virtual const UiTheme &Theme() const noexcept = 0;
    [[nodiscard]] virtual PhantomCore::ScreenVisual2DManager *Visuals() const noexcept = 0;
    [[nodiscard]] virtual PhantomCore::AudioSystem &Audio() const noexcept = 0;
    // Null in offscreen contexts (tests, captures): window options then show the saved values.
    [[nodiscard]] virtual PhantomCore::IWindowControl *Window() const noexcept = 0;
    [[nodiscard]] virtual PhantomCore::Visual2DCanvas &Canvas() const noexcept = 0;
    // The scrolling body the fields live in, and its height for top-left layout.
    [[nodiscard]] virtual PhantomCore::Visual2DNode &Content() const noexcept = 0;
    [[nodiscard]] virtual float ContentHeight() const noexcept = 0;
    [[nodiscard]] virtual bool IsOpen() const noexcept = 0;

    // While a group creates its fields: the top of the next captioned field, control without a caption or inline row
    // block.
    [[nodiscard]] virtual float NextField(float controlHeight) = 0;
    [[nodiscard]] virtual float NextBareField(float controlHeight) = 0;
    [[nodiscard]] virtual float NextInlineRows(std::size_t rows) = 0;

    // The fields of a group are taller or shorter now: every section takes its new place, and the group then puts
    // its own fields at theirs (ContentHeight has changed). Nothing when the heights are as they were.
    virtual void FieldHeightsChanged() = 0;

    // The Songs folders the last scan did not find, as the player's options resolve them.
    [[nodiscard]] virtual std::span<const std::filesystem::path> MissingSongsFolders() const noexcept = 0;
    // The Windows dialog that asks for a folder; nothing when the player cancelled or it failed, which the footer says.
    [[nodiscard]] virtual std::optional<std::filesystem::path> PickFolder(const std::wstring &title) = 0;

    // Saves and records a failure in the footer; true when Option.ini was written.
    virtual bool Save(const OptionValues &candidate) = 0;
    virtual void SetStatus(OptionsStatus status) noexcept = 0;
    [[nodiscard]] virtual OptionsStatus Status() const noexcept = 0;
    // The detail under the notice; engine calls write their error into it.
    [[nodiscard]] virtual std::string &StatusDetail() noexcept = 0;
    [[nodiscard]] virtual std::wstring StatusText(bool &error) const = 0;
    virtual void RefreshStatus() = 0;
    virtual void RefreshTexts() = 0;

    virtual void CancelKeyboardEdit() = 0;
    // One keyboard edit at a time: keeper's own edit (an engine field that took the focus) stays, every other ends.
    virtual void CancelOtherKeyboardEdits(const OptionsGroup &keeper) = 0;
    virtual void CollapseCombos() = 0;
    // A layout change outside input handling: the router hit-tests again on its next call.
    virtual void InvalidateHitTest() noexcept = 0;
    // The skin set changed: icons and skin pictures of every group are loaded again.
    virtual void SkinChanged() = 0;

    // Icons come from the skin's Common/Icons; bounds are from the parent's top-left.
    virtual PhantomCore::Visual2DNode &CreateIcon(PhantomCore::Visual2DNode &parent, PhantomCore::Rect bounds,
                                                  std::string key, PhantomCore::Color tint, std::string name) = 0;
    virtual void SetIconKey(PhantomCore::Visual2DNode &icon, std::string key) = 0;
    virtual void RefreshIcons() = 0;
    virtual void BindPart(PhantomCore::Visual2DNode &node, std::string key) = 0;

  public:
    // Lends this object to PhantomCore::Borrowed; no Borrowed may still point at it when it goes.
    [[nodiscard]] const PhantomCore::BorrowAnchor &Borrows() const noexcept { return borrows_; }

  private:
    // The anchor, in the interface so every implementation lends itself. It is checked after the implementation's
    // members are gone.
    [[msvc::no_unique_address]] PhantomCore::BorrowAnchor borrows_;
};

// Options that belong together: all fields of a section (General, Display, Audio, Input) or a part of them (Visual's skin,
// its difficulty and each game mode's own share of that). It owns its controls from creation to shutdown, says how tall
// its fields are so the panel can lay the sections out, and applies and saves its own options. Adding an option changes
// only its group, and adding a group or a category only the list the panel makes them from.
class OptionsGroup
{
  public:
    explicit OptionsGroup(OptionsContext &context) noexcept : context_(context) {}
    virtual ~OptionsGroup() = default;
    OptionsGroup(const OptionsGroup &) = delete;
    OptionsGroup &operator=(const OptionsGroup &) = delete;

    // Reads what the fields depend on (the Input group's key layouts) before the layout is measured.
    virtual void Load() {}
    // Field heights in creation order, each including its gap above; Create must take exactly these.
    [[nodiscard]] virtual std::vector<float> FieldHeights() const = 0;
    virtual void Create() = 0;
    // Captions and shown values, after a language, skin or saved value changed.
    virtual void Refresh() = 0;
    // Every frame while the drawer shows, with the seconds since the last one: a value that changes by itself (the output's latency) is read again, and
    // drawn again only when what it shows changed.
    virtual void Update(double) {}
    virtual void Shutdown() noexcept = 0;

    // Clicks and selections on its own controls; false leaves the action to the next group.
    [[nodiscard]] virtual bool ProcessAction(const PhantomCore::Action &action) = 0;
    // A report that the overlay layer closed one of its dialogs on its own (Modal::WasDismissed): the group drops
    // what it waited for there. It comes from a hidden node, so it passes no visibility check first.
    [[nodiscard]] virtual bool ProcessDismissed(const PhantomCore::Action &) { return false; }
    // Drags on its own controls, asked in section order before the panel scrolls.
    [[nodiscard]] virtual OptionsPointer ProcessPointer(const PhantomCore::InputState &input,
                                                        std::optional<PhantomCore::Point> canvasPointer,
                                                        PhantomCore::NodeId hoveredNode);
    // The wheel over a list of this group that scrolls inside itself; false leaves it to the body.
    [[nodiscard]] virtual bool ScrollAt(PhantomCore::Point, float) { return false; }
    // A keyboard edit of this group (a number being typed, a key being captured).
    [[nodiscard]] virtual bool OwnsKeyboard() const noexcept { return false; }
    virtual void HandleKey(std::uint16_t virtualKey);
    virtual void CancelKeyboardEdit() {}
    virtual void AppendCombos(std::vector<PhantomCore::Visual2DNode *> &combos) const;

    // The panel opens or closes by toggling (every drag stops), or closes by Escape or its button.
    virtual void OnToggle() {}
    virtual void OnOpened() {}
    virtual void OnClosed() {}
    virtual void OnSkinChanged() {}
    // Views of the shared footer notice outside the footer (the key settings modal).
    virtual void OnStatusChanged() {}
    // The volumes changed and nothing else did (OptionSettings::VolumeRevision): the rows that show them follow.
    virtual void OnVolumesChanged() {}
    // A footer notice while nothing failed (the fallback output, an unavailable driver, a pending restart).
    [[nodiscard]] virtual std::wstring Notice() const { return {}; }

    // A centred modal of this group (the key settings) while it is shown: only its controls take actions.
    [[nodiscard]] virtual const PhantomCore::Visual2DNode *VisibleModal() const noexcept { return nullptr; }
    virtual void EscapeModal() {}
    virtual void UpdateModal(PhantomCore::NodeId hoveredNode);
    // The keys of a modal with a text field, which reads Escape and Enter itself (an IME composition keeps them). True
    // when it is one; the panel then gives it no key another way.
    [[nodiscard]] virtual bool ProcessModalInput(const PhantomCore::InputState &, const PhantomCore::KeyboardResult &)
    {
        return false;
    }
    // A text field of this group to give the keyboard focus, once.
    [[nodiscard]] virtual std::optional<PhantomCore::NodeId> TakeFocusRequest() noexcept { return std::nullopt; }

  protected:
    // A white drop-down box with its 2px field line, `top` below the body's top.
    PhantomCore::Visual2DNode &CreateCombo(const std::string &name, float top, std::vector<std::wstring> items = {});
    // A caption with a white drop-down box under it and the 2px field line, at the next field's top.
    PhantomCore::Visual2DNode &CreateComboField(const std::string &name,
                                                PhantomCore::Borrowed<PhantomCore::Visual2DNode> &label,
                                                std::vector<std::wstring> items = {});
    // The same in a field fieldControlHeight tall, with room under the drop-down for more controls.
    PhantomCore::Visual2DNode &CreateComboField(const std::string &name,
                                                PhantomCore::Borrowed<PhantomCore::Visual2DNode> &label,
                                                std::vector<std::wstring> items, float fieldControlHeight);
    // A caption with a row of segmented tabs (SegmentedTabsLook) under it, at the next field's top; the caller gives
    // the tabs (ShowSegmentTabs) and the chosen one.
    PhantomCore::Visual2DNode &CreateTabField(const std::string &name,
                                              PhantomCore::Borrowed<PhantomCore::Visual2DNode> &label);
    // A row of segmented tabs, `top` below the body's top.
    PhantomCore::Visual2DNode &CreateTabs(const std::string &name, float top);

    PhantomCore::Borrowed<OptionsContext> context_; // The panel, which owns every group.
};

// What the rail and the section header show of a category: the name its nodes carry (Options.Rail.<name>,
// Options.Section.<name>), its skin icon and the text key of its name.
struct OptionsCategoryTitle
{
    std::string name, iconKey, textKey;
};

// One section of the options body and its rail button: the groups below its header, from the top down.
struct OptionsCategory
{
    OptionsCategoryTitle title;
    std::vector<std::unique_ptr<OptionsGroup>> groups;
};
