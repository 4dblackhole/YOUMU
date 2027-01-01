#pragma once

#include "App/OptionSettings.h"
#include "App/SkinSetSelection.h"
#include "PhantomCore.h"
#include "Presentation/OptionsPanel/Submodules/OptionsGroup.h"
#include "Presentation/UiTheme.h"
#include "Presentation/UiKit.h"
#include "Texts/TextCatalog.h"

#include <array>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

// The left options drawer (UI-02): a category rail and one scrolling body in which the General, Display, Visual,
// Audio and Input sections follow each other. Every choice applies and saves at once.
//
// While it is open the screen behind it takes no click and no key, as in osu!lazer: it is dimmed and moved a little
// right, a press and release outside the drawer only closes the drawer, and the wheel outside it scrolls what is
// there. The host skips its own keys and clicks while IsOpen and moves its board by ScreenShift.
//
// The panel owns the drawer: its frame, the rail, section layout and scrolling, the slide animation, input
// distribution, saving and the footer notice. Each section is an OptionsCategory of one or more groups (OptionsGeneral,
// OptionsDisplay, OptionsSkin, OptionsDifficulty and the modes' of OptionsModes, OptionsAudio, OptionsInput under
// OptionsPanel/Submodules), which create, refresh and apply their own options through OptionsContext, which the panel
// implements.
class OptionsPanel final : private OptionsContext
{
  public:
    // canvas: the host's, which releases the panel before the Canvas. audio: the engine's. skin, theme: the game
    // client's, which outlive the Scene views that own a panel; the Skin group changes the skin. window and visuals may be
    // null (tests).
    OptionsPanel(PhantomCore::Visual2DCanvas &canvas, PhantomCore::AudioSystem &audio, TextCatalog &texts,
                 OptionSettings &options, SkinSetSelection &skin, const UiTheme &theme,
                 PhantomCore::IWindowControl *window = nullptr, PhantomCore::ScreenVisual2DManager *visuals = nullptr);
    ~OptionsPanel() override;
    OptionsPanel(const OptionsPanel &) = delete;
    OptionsPanel &operator=(const OptionsPanel &) = delete;

    void Toggle();
    void Update(double deltaSeconds);
    // True consumes a panel keyboard command, including the closing frame.
    // keys: what the screen's keyboard router took this Update (a text field of the drawer keeps Escape and Enter).
    bool ProcessInput(const PhantomCore::InputState &input, std::optional<PhantomCore::Point> canvasPointer,
                      PhantomCore::NodeId hoveredNode, PhantomCore::Visual2DInputRouter &inputRouter,
                      const PhantomCore::KeyboardResult &keys = {});
    // A text field to give the keyboard focus, once (ui_modal::FocusField); a screen asks before its keyboard router runs.
    [[nodiscard]] std::optional<PhantomCore::NodeId> TakeFocusRequest() noexcept;
    bool HandleKey(std::uint16_t virtualKey, PhantomCore::Visual2DInputRouter &inputRouter);
    [[nodiscard]] bool ProcessAction(const PhantomCore::Action &action);
    void RefreshTexts() override;
    // The Songs folders the screen's last scan did not find; its list says so.
    void ShowMissingSongsFolders(std::span<const std::filesystem::path> folders);
    // Replaces the Windows folder dialog; tests answer without a window.
    using FolderPicker = std::function<std::optional<std::filesystem::path>()>;
    void SetFolderPicker(FolderPicker picker) { folderPicker_ = std::move(picker); }
    // A number being typed or a key being captured in any group.
    [[nodiscard]] bool OwnsKeyboard() const noexcept;
    [[nodiscard]] bool IsVisible() const noexcept;
    // How many times the whole drawer was refreshed (RefreshTexts) so far; tests count them.
    [[nodiscard]] std::uint64_t FullRefreshes() const noexcept { return fullRefreshes_; }
    // Whether the drawer holds the screen's input: from the opening on until it closes, not while it slides out.
    [[nodiscard]] bool IsOpen() const noexcept override { return targetOpen_; }
    // Whether the open drawer, without a window over it, is under pointer and so takes the wheel itself.
    [[nodiscard]] bool TakesWheelAt(std::optional<PhantomCore::Point> pointer) const noexcept;
    // How far right the host's board stands now, in Canvas units; it moves with the drawer.
    [[nodiscard]] float ScreenShift() const noexcept;

  private:
    struct Section
    {
        OptionsCategoryTitle title;
        std::size_t firstGroup{}, groupCount{}; // Its groups in groups_.
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> railButton, railIcon, railLabel;
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> headerIcon, headerLabel, rule;
        float top{}, height{};
    };

    // OptionsContext: what the groups use.
    [[nodiscard]] TextCatalog &Texts() const noexcept override { return *texts_; }
    [[nodiscard]] OptionSettings &Settings() const noexcept override { return *options_; }
    [[nodiscard]] SkinSetSelection &Skin() const noexcept override { return *skin_; }
    [[nodiscard]] const UiFonts &Fonts() const noexcept override { return theme_->Fonts(); }
    [[nodiscard]] const UiTheme &Theme() const noexcept override { return *theme_; }
    [[nodiscard]] PhantomCore::ScreenVisual2DManager *Visuals() const noexcept override { return visuals_.Get(); }
    [[nodiscard]] PhantomCore::AudioSystem &Audio() const noexcept override { return *audio_; }
    [[nodiscard]] PhantomCore::IWindowControl *Window() const noexcept override { return window_.Get(); }
    [[nodiscard]] PhantomCore::Visual2DCanvas &Canvas() const noexcept override { return *canvas_; }
    [[nodiscard]] PhantomCore::Visual2DNode &Content() const noexcept override { return *content_; }
    [[nodiscard]] float ContentHeight() const noexcept override { return contentHeight_; }
    [[nodiscard]] float NextField(float controlHeight) override;
    [[nodiscard]] float NextBareField(float controlHeight) override;
    [[nodiscard]] float NextInlineRows(std::size_t rows) override;
    void FieldHeightsChanged() override;
    [[nodiscard]] std::span<const std::filesystem::path> MissingSongsFolders() const noexcept override
    {
        return missingSongsFolders_;
    }
    [[nodiscard]] std::optional<std::filesystem::path> PickFolder(const std::wstring &title) override;
    bool Save(const OptionValues &candidate) override;
    void SetStatus(OptionsStatus status) noexcept override { status_ = status; }
    [[nodiscard]] OptionsStatus Status() const noexcept override { return status_; }
    [[nodiscard]] std::string &StatusDetail() noexcept override { return statusDetail_; }
    [[nodiscard]] std::wstring StatusText(bool &error) const override;
    void RefreshStatus() override;
    void CancelKeyboardEdit() override;
    void CancelOtherKeyboardEdits(const OptionsGroup &keeper) override;
    void CollapseCombos() override;
    void InvalidateHitTest() noexcept override { hitTestDirty_ = true; }
    void SkinChanged() override;
    PhantomCore::Visual2DNode &CreateIcon(PhantomCore::Visual2DNode &parent, PhantomCore::Rect bounds, std::string key,
                                          PhantomCore::Color tint, std::string name) override;
    void SetIconKey(PhantomCore::Visual2DNode &icon, std::string key) override;
    void RefreshIcons() override;
    void BindPart(PhantomCore::Visual2DNode &node, std::string key) override;

    // Drawer frame, rail and section navigation (OptionsRail).
    void CreateFrame();
    void CreateRail();
    void CreateSections();
    void LayoutSections();
    // The section's groups, from the top down.
    [[nodiscard]] std::span<const std::unique_ptr<OptionsGroup>> GroupsOf(const Section &section) const noexcept;
    void CreateSectionHeader(std::size_t index);
    void RefreshRail();
    void UpdateRailExpansion();
    void ApplyRailWidth();
    void ScrollToSection(std::size_t index);
    void SpySection();
    // Whether the body, scrolled to offset, has come to the section (see SpySection).
    [[nodiscard]] bool ReachedSection(std::size_t index, float offset) const;
    void UpdateContentLayout();
    void UpdateScrollbar();
    // The body's scroll view, the one owner of its position.
    [[nodiscard]] PhantomCore::ScrollViewComponent &View() const;
    [[nodiscard]] bool BarDragging() const;
    // Scrolls the body by hand (the wheel, a body drag), which lets go of a rail-held section.
    void ScrollBodyBy(float delta, PhantomCore::Visual2DInputRouter &inputRouter);
    // Takes up a move of the view made elsewhere (its bar) the same way.
    void FollowScroll(PhantomCore::Visual2DInputRouter &inputRouter);
    [[nodiscard]] std::vector<PhantomCore::Visual2DNode *> Combos() const;
    // An open drop-down owns the wheel: its list scrolls (or closes) and the body stays put.
    [[nodiscard]] bool AnyComboExpanded() const;
    // The group whose modal is shown (the key settings), if any.
    [[nodiscard]] OptionsGroup *ModalGroup() const noexcept;
    bool CanProcessAction(PhantomCore::NodeId source) const noexcept;
    struct Icon;
    void ApplyIcon(Icon &icon);
    void LayoutFooter();

    void Close(PhantomCore::Visual2DInputRouter *inputRouter);
    // How far the drawer is out, 0 to 1, eased.
    [[nodiscard]] float SlideShare() const noexcept;
    void ApplyAnimationPosition();
    // Closes the drawer when a mouse button went down and up again outside it.
    void CloseOnOutsideClick(const PhantomCore::InputState &input, PhantomCore::NodeId hoveredNode,
                             PhantomCore::Visual2DInputRouter &inputRouter);
    void ApplyScrollOffset(PhantomCore::Visual2DInputRouter &inputRouter);
    // Drags of the groups, then the scrollbar, the wheel and the body drag.
    bool ProcessPointer(const PhantomCore::InputState &input, std::optional<PhantomCore::Point> canvasPointer,
                        PhantomCore::NodeId hoveredNode, PhantomCore::Visual2DInputRouter &inputRouter);

    static constexpr float AnimationSeconds = 0.2F;

    // The groups of every section in the body's order; each owns its controls.
    std::vector<std::unique_ptr<OptionsGroup>> groups_;

    // Frame. These and the other node pointers (sections_, icons_) borrow nodes of the Canvas, which owns them.
    // dim_ covers the screen behind the drawer and takes every press there.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> dim_, panel_, rail_, title_, close_, headerRule_;
    // viewport_ is the body's scroll view and scrollbar_ its bar. content_ holds the sections in their own top-down
    // layout, as tall as the body; it hangs from the top of the view's content node, which the view moves.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> viewport_, content_, scrollbar_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> footer_, footerRule_, statusBar_, statusIcon_, statusLabel_;
    // A skin line icon, its key and the image its sprite draws (ended with the panel, which its host ends before the
    // Canvas).
    struct Icon
    {
        std::reference_wrapper<PhantomCore::Visual2DNode> node;
        std::string key;
        PhantomCore::ImageLease image;
    };
    std::vector<Icon> icons_;
    std::vector<Section> sections_; // One per category.
    std::size_t activeSection_{};
    std::optional<std::size_t> railSkinSection_;
    // A rail click keeps its section lit until the body is scrolled by hand.
    std::optional<std::size_t> heldSection_;
    float contentHeight_{}, viewportHeight_{}, footerHeight_{};
    float layoutCursor_{};
    // The view's revision the body layout last took up.
    std::uint64_t followedRevision_{};
    // railStayed_: the engine told that the pointer stayed on the rail long enough to expand it.
    bool railPointerInside_{}, railStayed_{}, railExpanded_{};
    // Layout changes outside ProcessInput invalidate the router's hit test on its next call.
    bool hitTestDirty_{};
    std::vector<std::filesystem::path> missingSongsFolders_;
    FolderPicker folderPicker_;
    // Rail names and the close key; it runs in ProcessInput.
    PhantomCore::Tooltip tooltip_;

    PhantomCore::Borrowed<TextCatalog> texts_;
    PhantomCore::Borrowed<OptionSettings> options_;
    // Owned by the game client, which outlives every Scene and its views.
    PhantomCore::Borrowed<SkinSetSelection> skin_;
    PhantomCore::Borrowed<const UiTheme> theme_;   // The same.
    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    PhantomCore::Borrowed<PhantomCore::AudioSystem> audio_;
    PhantomCore::Borrowed<PhantomCore::IWindowControl> window_;
    PhantomCore::Borrowed<PhantomCore::Visual2DCanvas> canvas_;
    OptionsStatus status_{};
    std::string statusDetail_;
    PhantomCore::NodeId panelId_{};
    std::optional<PhantomCore::Point> previousDragPoint_;
    float animationProgress_{};
    bool targetOpen_{};
    bool dragging_{};
    // The mouse button that went down outside the drawer and is still held.
    std::optional<PhantomCore::MouseButton> outsidePress_;
    // The option revisions the drawer shows: a new Revision refreshes the whole drawer, a new VolumeRevision only the
    // volume rows (OptionsGroup::OnVolumesChanged).
    std::uint64_t optionRevision_{}, volumeRevision_{};
    std::uint64_t themeRevision_{};
    std::uint64_t fullRefreshes_{};
};
