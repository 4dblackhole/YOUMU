#include "OptionsInput.h"
#include "App/SkinSetSelection.h"
#include "Mode/PlayGameModeFactory.h"
#include "OptionsPanelStyle.h"
#include "Presentation/ModePresentation.h"
#include "Presentation/SkinVisualComponent.h"
#include "Presentation/DisplayText.h"
#include "Contract/ContractFailure.h"
#include <algorithm>
#include <variant>

using namespace PhantomCore;

using namespace options_ui;
namespace
{
    // Key settings modal (UI-02): 432 wide, four binding columns of one main and three auxiliary slots.
    constexpr float ModalWidth = 432, ModalHeight = 314, ModalPadding = 24;
    constexpr float GridTop = 78, ColumnGap = 10, HeadHeight = 34, FaceHeight = 24;
    constexpr float MainTop = GridTop + HeadHeight + 6, MainHeight = 48, SubTop = MainTop + MainHeight + 10;
    constexpr float SubHeight = 34, SubPitch = 40, ClearSize = 22;
    constexpr float StatusHeight = 46, StatusTextWidth = 346;
    constexpr Color Transparent{1, 1, 1, 0};
    constexpr auto SlotColor = ui_colors::Faded(ui_colors::White, .8F), EmptySlotColor = ui_colors::Faded(ui_colors::White, .45F);

    std::wstring KeyName(std::uint16_t key, const TextCatalog &catalog)
    {
        const UINT scan = MapVirtualKeyW(key, MAPVK_VK_TO_VSC_EX);
        LONG flags = static_cast<LONG>((scan & 0xff) << 16);
        if ((scan & 0xff00) != 0)
            flags |= 1 << 24;
        wchar_t name[128]{};
        if (GetKeyNameTextW(flags, name, 128) > 0)
            return name;
        return std::wstring(catalog.Get("Options.virtualKeyPrefix")) + std::to_wstring(key);
    }
    float ColumnWidth(const std::size_t columns)
    {
        const auto count = static_cast<float>(std::max<std::size_t>(columns, 1));
        return (ModalWidth - 2 * ModalPadding - ColumnGap * (count - 1)) / count;
    }
    Rect SlotBounds(const std::size_t column, const std::size_t slot, const float width)
    {
        const float x = ModalPadding + (width + ColumnGap) * static_cast<float>(column);
        if (slot == 0)
            return {x, MainTop, width, MainHeight};
        return {x, SubTop + SubPitch * static_cast<float>(slot - 1), width, SubHeight};
    }
    InputKeyOverrides SavedOverrides(const OptionValues &values, const std::string &mode)
    {
        const auto saved = values.modeKeys.find(mode);
        return saved == values.modeKeys.end() ? InputKeyOverrides{} : saved->second;
    }
    // The layout with the keys of saved settings. Those always fit, since OptionSettings refuses to keep keys a
    // layout does not take; a problem here is a program error (FailContract).
    [[nodiscard]] ModeInputLayout ResolveSaved(const ModeInputLayout &layout, const OptionValues &values)
    {
        auto resolved = ResolveInputLayout(layout, SavedOverrides(values, layout.modeId));
        if (const auto *problem = std::get_if<std::string>(&resolved))
            FailContract(*problem);
        return std::move(std::get<ModeInputLayout>(resolved));
    }
    // A newly assigned key leaves every other slot of the same mode that used it unassigned,
    // whichever binding or slot (primary included) that was. The changed bindings are saved too.
    void UnassignKeyElsewhere(ModeInputLayout &layout, std::map<std::string, std::vector<std::uint16_t>> &saved,
                              const std::uint16_t key, const std::string_view keptBinding, const std::size_t keptSlot)
    {
        if (key == 0)
            return;
        for (auto &binding : layout.bindings)
            for (std::size_t slot = 0; slot < binding.keys.size(); ++slot)
            {
                const bool kept = binding.id == keptBinding && slot == keptSlot;
                if (kept || binding.keys[slot] != key)
                    continue;
                binding.keys[slot] = 0;
                saved[binding.id] = binding.keys;
            }
    }
} // namespace

void OptionsInput::Load()
{
    inputLayouts_ = AvailableInputLayouts();
}

std::vector<float> OptionsInput::FieldHeights() const
{
    constexpr float control = FieldHeight(ControlHeight);
    std::vector<float> heights{control}; // The restart key, then each mode's keys.
    for (const auto &layout : inputLayouts_)
    {
        const auto *presentation = FindModePresentation(layout.modeId);
        if (presentation && presentation->keyOverlay)
        {
            heights.push_back(FieldHeight(KeyCardHeight));
            continue;
        }
        for (const auto &binding : layout.bindings)
            heights.insert(heights.end(), binding.keys.size(), control);
    }
    return heights;
}

void OptionsInput::Create()
{
    CreateRestartKeyControl();
    auto &content = context_->Content();
    for (const auto &layout : inputLayouts_)
    {
        const auto *presentation = FindModePresentation(layout.modeId);
        if (presentation && presentation->keyOverlay)
        {
            CreateKeyOverlay(layout, *presentation->keyOverlay);
            continue;
        }
        // A mode without an overlay edits each binding slot on its own row.
        modeLabels_.emplace_back();
        for (const auto &binding : layout.bindings)
            for (std::size_t slot = 0; slot < binding.keys.size(); ++slot)
            {
                KeyRow row{layout.modeId, binding.id, binding.displayName, slot};
                const auto name = "Options.Key." + row.mode + "." + row.binding + "." + std::to_string(slot);
                const float top = context_->NextField(ControlHeight);
                row.label = CreateFieldLabel(context_->Fonts(), content, top, name + ".Label");
                row.button = CreateButton(
                    content, TopLeft({ContentLeft, top + ControlOffset, FieldWidth, ControlHeight},
                                     context_->ContentHeight()),
                    L"", name);
                StyleFieldButton(context_->Fonts(), *row.button, true);
                AddFieldLine(content, *row.button, name + ".Line");
                keyRows_.push_back(std::move(row));
            }
    }
}

// The Input section card: the mode name above, the key summary inside.
void OptionsInput::CreateKeyCard(KeyOverlay &overlay, const ModeInputLayout &layout, const std::string &prefix)
{
    auto &content = context_->Content();
    const float top = context_->NextField(KeyCardHeight);
    modeLabels_.emplace_back(CreateFieldLabel(context_->Fonts(), content, top, "Options.Keys." + layout.modeId));
    overlay.open = CreateButton(
        content, TopLeft({ContentLeft, top + ControlOffset, FieldWidth, KeyCardHeight}, context_->ContentHeight()), L"",
        prefix + ".OpenKeys");
    SetColors(*overlay.open, ui_colors::Faded(ui_colors::White, .7F), FieldHoverColor, FieldPressedColor, FieldDisabledColor);
    context_->BindPart(*overlay.open, "KeyCard");
    auto &marker = CreateSprite(*overlay.open, TopLeft({0, 0, 4, KeyCardHeight}, KeyCardHeight), {}, "Marker");
    SetPanelColor(marker, ui_colors::theme::Brand);
    context_->CreateIcon(*overlay.open, {16, 18, 28, 28}, "Icons.drum", ui_colors::theme::BrandText, "Icon");
    overlay.openTitle = CreateCaption(context_->Fonts(), *overlay.open, {56, 14, 206, 20}, 15, 700, HeadingColor,
                                      "Title");
    overlay.openSummary = PhantomCore::CreateLabel(*overlay.open, TopLeft({56, 34, 206, 16}, KeyCardHeight), L"",
                                                    "Summary");
    StyleNumber(context_->Fonts(), ui_node::Require<TextVisualComponent>(*overlay.openSummary), 12, 500,
                ui_colors::theme::Caption,
                TextAlignment::Leading, false);
    context_->CreateIcon(*overlay.open, {274, 23, 18, 18}, "Icons.chev-right", ui_colors::theme::BrandText, "Chevron");
}

// The modal: the engine dialog frame, a scrim over the whole canvas and the centred panel, above the drawer.
void OptionsInput::CreateKeyModal(KeyOverlay &overlay, const std::string &prefix)
{
    overlay.modal = std::make_unique<Modal>(context_->Canvas(), context_->Theme().Dialog(), prefix + ".Keys");
    overlay.modal->SetPanelSize({ModalWidth, ModalHeight});
    overlay.scrim = overlay.modal->Scrim();
    overlay.panel = overlay.modal->Panel();
    SetPanelColor(*overlay.panel, ModalColor);
    overlay.title = CreateCaption(context_->Fonts(), *overlay.panel, {ModalPadding, 28, 300, 32}, 26, 900, HeadingColor,
                                  prefix + ".Title");
    overlay.close = ui_kit::Button(context_->Theme().GhostButton(), *overlay.panel,
                                    TopLeft({ModalWidth - ModalPadding - 32, 28, 32, 32}, ModalHeight), L"",
                                    prefix + ".CloseKeys");
    context_->CreateIcon(*overlay.close, {6, 6, 20, 20}, "Icons.x", ui_colors::theme::BrandText, "Icon");
}

// Waiting and error notices sit on a strip that extends the panel downward.
void OptionsInput::CreateKeyStatus(KeyOverlay &overlay, const std::string &prefix)
{
    overlay.status = CreatePanel(*overlay.panel, {0, -StatusHeight, ModalWidth, StatusHeight}, prefix + ".Status");
    SetPanelColor(*overlay.status, ModalColor);
    auto &statusBar = CreateSprite(*overlay.status, TopLeft({ModalPadding, 0, 3, 30}, StatusHeight), {}, "Bar");
    SetPanelColor(statusBar, ui_colors::theme::Brand);
    overlay.statusIcon = context_->CreateIcon(*overlay.status, {ModalPadding + 12, 6, 18, 18}, "Icons.info",
                                              ui_colors::theme::Brand, "Icon");
    auto &statusText = PhantomCore::CreateLabel(*overlay.status, TopLeft({ModalPadding + 38, 0, 346, 30}, StatusHeight),
                                                L"", "Text");
    StyleText(context_->Fonts(), ui_node::Require<TextVisualComponent>(statusText), 13, 600, ui_colors::theme::Brand);
    overlay.status->SetVisible(false);
}

// Column heads reuse the gameplay input panel's key faces, scaled to one height.
void OptionsInput::CreateKeyFaces(KeyOverlay &overlay, const ModeKeyOverlay &description, const std::size_t columns,
                                  const float width, const std::string &prefix)
{
    float faceTop = 0, faceHeight = 0;
    for (std::size_t i = 0; i < description.faces.size(); ++i)
    {
        const auto &bounds = description.faces[i].sourceBounds;
        faceTop = i == 0 ? bounds.y : std::min(faceTop, bounds.y);
        faceHeight = std::max(faceHeight, bounds.height);
    }
    const float faceScale = faceHeight > 0 ? FaceHeight / faceHeight : 0.0F;
    overlay.faces.assign(description.faces.size(), {});
    for (std::size_t i = 0; i < description.faces.size() && i < columns; ++i)
    {
        const auto &face = description.faces[i];
        const float faceWidth = face.sourceBounds.width * faceScale;
        const float left = SlotBounds(i, 0, width).x + (width - faceWidth) * 0.5F;
        auto &key = CreateSprite(*overlay.panel,
                                 TopLeft({left, GridTop + (face.sourceBounds.y - faceTop) * faceScale, faceWidth,
                                          face.sourceBounds.height * faceScale},
                                         ModalHeight),
                                 {}, prefix + ".KeyImage");
        ui_node::Require<SpriteVisualComponent>(key).SetTint(face.tint);
        overlay.faces[i] = key;
    }
}

// Slots keep their slot number, including empty auxiliary keys.
void OptionsInput::CreateKeySlots(KeyOverlay &overlay, const ModeInputLayout &layout, const float width)
{
    const auto columns = layout.bindings.size();
    overlay.firstRow = keyRows_.size();
    for (std::size_t column = 0; column < columns; ++column)
    {
        const auto &binding = layout.bindings[column];
        for (std::size_t slot = 0; slot < binding.keys.size(); ++slot)
        {
            KeyRow row{layout.modeId, binding.id, binding.displayName, slot};
            const auto name = "Options.Key." + row.mode + "." + row.binding + "." + std::to_string(slot);
            const auto bounds = SlotBounds(column, slot, width);
            row.button = CreateButton(*overlay.panel, TopLeft(bounds, ModalHeight), L"", name);
            SetPanelColor(*row.button, slot == 0 ? SlotColor : EmptySlotColor);
            if (slot > 0)
            {
                // The clear button shows only while its slot is pointed at.
                row.clear = ui_kit::Button(context_->Theme().GhostButton(), *overlay.panel,
                                            TopLeft({bounds.x + bounds.width - ClearSize - 2,
                                                     bounds.y + (bounds.height - ClearSize) * 0.5F, ClearSize, ClearSize},
                                                    ModalHeight),
                                            L"", name + ".Clear");
                row.clear->SetZIndex(2);
                context_->CreateIcon(*row.clear, {4, 4, 14, 14}, "Icons.x", ui_colors::theme::Caption, "Icon");
                row.clear->SetVisible(false);
            }
            keyRows_.push_back(std::move(row));
        }
    }
}

void OptionsInput::CreateKeyOverlay(const ModeInputLayout &layout, const ModeKeyOverlay &description)
{
    const std::string prefix(description.nodePrefix);
    KeyOverlay overlay{&description, layout.modeId};
    CreateKeyCard(overlay, layout, prefix);
    CreateKeyModal(overlay, prefix);
    CreateKeyStatus(overlay, prefix);
    const auto columns = layout.bindings.size();
    const float width = ColumnWidth(columns);
    CreateKeyFaces(overlay, description, columns, width, prefix);
    CreateKeySlots(overlay, layout, width);
    overlay.rowCount = keyRows_.size() - overlay.firstRow;
    keyOverlays_.push_back(std::move(overlay));
    RefreshKeyImages();
}

OptionsInput::KeyOverlay *OptionsInput::VisibleKeyOverlay() noexcept
{
    const auto found = std::ranges::find_if(keyOverlays_, [](const KeyOverlay &overlay) {
        return overlay.modal->IsOpen();
    });
    return found == keyOverlays_.end() ? nullptr : &*found;
}

const OptionsInput::KeyOverlay *OptionsInput::VisibleKeyOverlay() const noexcept
{
    const auto found = std::ranges::find_if(keyOverlays_, [](const KeyOverlay &overlay) {
        return overlay.modal->IsOpen();
    });
    return found == keyOverlays_.end() ? nullptr : &*found;
}

const Visual2DNode *OptionsInput::VisibleModal() const noexcept
{
    const auto *overlay = VisibleKeyOverlay();
    return overlay ? overlay->panel.Get() : nullptr;
}

void OptionsInput::EscapeModal()
{
    // Escape first ends a key wait, then closes the modal.
    if (captureRow_)
        context_->CancelKeyboardEdit();
    else
        HideKeyOverlays();
}

void OptionsInput::HideKeyOverlays() noexcept
{
    for (auto &overlay : keyOverlays_)
        overlay.modal->Close();
}

void OptionsInput::ShowKeyOverlay(KeyOverlay &overlay)
{
    context_->CancelKeyboardEdit();
    context_->CollapseCombos();
    RefreshKeyImages();
    context_->RefreshIcons();
    // The frame follows the current logical size, which grows on wide windows.
    overlay.modal->Open();
    RefreshKeyOverlay(overlay);
    context_->InvalidateHitTest();
}

void OptionsInput::RefreshKeyImages()
{
    auto *visuals = context_->Visuals();
    if (!visuals)
        return;
    for (auto &overlay : keyOverlays_)
    {
        overlay.faceImages.resize(overlay.faces.size());
        for (std::size_t i = 0; i < overlay.faces.size(); ++i)
        {
            if (!overlay.faces[i])
                continue;
            const auto path = context_->Skin().Image("InGame", std::string(overlay.description->faces[i].skinImage));
            auto &sprite = ui_node::Require<SpriteVisualComponent>(*overlay.faces[i]);
            overlay.faces[i]->SetVisible(!path.empty());
            if (path.empty())
                continue;
            // A face that does not decode in a user skin shows the Default Skin's face. The new lease is taken and
            // set before the face's previous one ends.
            ImageLease face = LeaseSkinImage(*visuals, context_->Skin(), path);
            sprite.SetImage(face.Get());
            overlay.faceImages[i] = std::move(face);
        }
    }
}

void OptionsInput::OnSkinChanged()
{
    RefreshKeyImages();
}

void OptionsInput::OnToggle()
{
    HideKeyOverlays();
}

void OptionsInput::CreateRestartKeyControl()
{
    auto &content = context_->Content();
    const float top = context_->NextField(ControlHeight);
    restartKeyLabel_ = CreateFieldLabel(context_->Fonts(), content, top, "Options.RestartKey.Label");
    restartKeyButton_ = CreateButton(
        content, TopLeft({ContentLeft, top + ControlOffset, FieldWidth, ControlHeight}, context_->ContentHeight()), L"",
        "Options.RestartKey");
    StyleFieldButton(context_->Fonts(), *restartKeyButton_, true);
    AddFieldLine(content, *restartKeyButton_, "Options.RestartKey.Line");
}

void OptionsInput::RefreshRestartKeyControl()
{
    if (!restartKeyButton_)
        return;
    const auto &texts = context_->Texts();
    SetCaption(context_->Fonts(), *restartKeyLabel_, std::wstring(Options(context_->Texts()).restartKey));
    ui_node::Require<TextVisualComponent>(*restartKeyButton_)
        .SetText(capturingRestartKey_ ? std::wstring(L"···")
                                      : KeyName(context_->Settings().Values().restartKey, texts));
}

void OptionsInput::CaptureRestartKey(const std::uint16_t key)
{
    auto candidate = context_->Settings().Values();
    candidate.restartKey = key;
    // OptionSettings refuses a play key of any mode and the fixed game controls; the wait then continues.
    if (context_->Save(candidate))
        capturingRestartKey_ = false;
    RefreshRestartKeyControl();
    context_->RefreshStatus();
}

void OptionsInput::Refresh()
{
    RefreshKeyControls();
}

void OptionsInput::RefreshKeyControls()
{
    RefreshRestartKeyControl();
    auto &texts = context_->Texts();
    const auto &text = Options(texts);
    const auto &saved = context_->Settings().Values();
    std::size_t rowIndex = 0;
    for (std::size_t i = 0; i < inputLayouts_.size(); ++i)
    {
        if (auto *label = modeLabels_[i].Get())
            SetCaption(context_->Fonts(), *label, WideText(inputLayouts_[i].modeId));
        const auto resolved = ResolveSaved(inputLayouts_[i], saved);
        for (const auto &binding : resolved.bindings)
            for (std::size_t slot = 0; slot < binding.keys.size(); ++slot, ++rowIndex)
            {
                auto &row = keyRows_[rowIndex];
                if (row.label == nullptr)
                    continue;
                const auto name = InputBindingName(texts, row.mode, row.binding);
                SetCaption(context_->Fonts(), *row.label,
                           (name.empty() ? WideText(row.displayName) : std::wstring(name)) + L" · " +
                                           std::wstring(slot == 0 ? text.primary : text.auxiliary));
                ui_node::Require<TextVisualComponent>(*row.button)
                    .SetText(captureRow_ == rowIndex ? std::wstring(L"···")
                             : binding.keys[slot] == 0 ? std::wstring(display_text::NoValue)
                                                       : KeyName(binding.keys[slot], texts));
            }
    }
    for (auto &overlay : keyOverlays_)
        RefreshKeyOverlay(overlay);
}

void OptionsInput::RefreshKeyOverlay(KeyOverlay &overlay)
{
    auto &texts = context_->Texts();
    const auto &text = Options(texts);
    const std::wstring title(texts.Get(overlay.description->titleTextKey));
    SetCaption(context_->Fonts(), *overlay.title, title);
    SetCaption(context_->Fonts(), *overlay.openTitle, title);
    const auto layout = std::ranges::find(inputLayouts_, overlay.mode, &ModeInputLayout::modeId);
    const auto resolved = ResolveSaved(*layout, context_->Settings().Values());

    // Card summary: main keys, then the first auxiliary keys.
    std::wstring mains, subs;
    for (const auto &binding : resolved.bindings)
    {
        const auto separator = mains.empty() ? L"" : L" · ";
        const bool hasMain = !binding.keys.empty() && binding.keys[0] != 0;
        mains += separator + (hasMain ? KeyName(binding.keys[0], texts) : std::wstring(display_text::NoValue));
        const bool hasSub = binding.keys.size() > 1 && binding.keys[1] != 0;
        subs += separator + (hasSub ? KeyName(binding.keys[1], texts) : std::wstring(display_text::NoValue));
    }
    ui_node::Require<TextVisualComponent>(*overlay.openSummary).SetText(mains + L"  /  " + subs);

    std::size_t rowIndex = overlay.firstRow;
    for (const auto &binding : resolved.bindings)
        for (std::size_t slot = 0; slot < binding.keys.size(); ++slot, ++rowIndex)
        {
            auto &row = keyRows_[rowIndex];
            const bool waiting = captureRow_ == rowIndex;
            const bool empty = binding.keys[slot] == 0;
            row.assigned = !empty;
            const char *part = waiting ? "Keys.Slot.Waiting" : slot == 0 ? "Keys.Slot.Main"
                                                           : empty       ? "Keys.Slot.Empty"
                                                                         : "Keys.Slot.Sub";
            const auto fill = waiting ? FieldHoverColor : empty ? EmptySlotColor : SlotColor;
            SetSkinBaseStyle(*row.button, VisualStyle{fill, FieldHoverColor, FieldPressedColor, FieldDisabledColor});
            context_->BindPart(*row.button, part);
            auto &label = ui_node::Require<TextVisualComponent>(*row.button);
            if (waiting)
            {
                label.SetText(L"···");
                StyleText(context_->Fonts(), label, 17, 800, ui_colors::theme::Brand, TextAlignment::Center);
            }
            else if (empty)
            {
                label.SetText(L"+");
                StyleText(context_->Fonts(), label, 18, 600, ui_colors::Faded(ui_colors::theme::Caption, .6F), TextAlignment::Center);
            }
            else
            {
                label.SetText(KeyName(binding.keys[slot], texts));
                StyleNumber(context_->Fonts(), label, slot == 0 ? 24.0F : 17.0F, 800, HeadingColor,
                            TextAlignment::Center);
            }
        }

    // The notice appears only while waiting for a key or after a rejected one.
    bool error = false;
    std::wstring notice;
    if (captureRow_ && *captureRow_ >= overlay.firstRow && *captureRow_ < overlay.firstRow + overlay.rowCount)
        notice = text.pressKey;
    if (context_->Status() != OptionsStatus::None)
        notice = context_->StatusText(error);
    overlay.status->SetVisible(!notice.empty());
    // The strip grows downward with the wrapped notice.
    notice = WrapText(notice, 13, StatusTextWidth);
    const float textHeight = 12 + 18 * static_cast<float>(1 + std::ranges::count(notice, L'\n'));
    const float stripHeight = std::max(StatusHeight, textHeight + 16);
    overlay.status->SetBounds({0, -stripHeight, ModalWidth, stripHeight});
    const auto colour = error ? ui_colors::theme::Danger : ui_colors::theme::Brand;
    for (const auto &child : overlay.status->Children())
    {
        if (child->Name() == "Text")
        {
            child->SetBounds(TopLeft({ModalPadding + 38, 0, StatusTextWidth, textHeight}, stripHeight));
            SetCaption(context_->Fonts(), *child, notice);
            ui_node::Require<TextVisualComponent>(*child).SetTextColor(colour);
        }
        else if (child->Name() == "Bar")
        {
            child->SetBounds(TopLeft({ModalPadding, 0, 3, textHeight}, stripHeight));
            SetPanelColor(*child, colour);
        }
        else if (child.get() == overlay.statusIcon)
            child->SetBounds(TopLeft({ModalPadding + 12, (std::min(textHeight, 30.0F) - 18) * 0.5F, 18, 18},
                                     stripHeight));
    }
    context_->SetIconKey(*overlay.statusIcon, error ? "Icons.alert" : "Icons.info");
    TintIcon(*overlay.statusIcon, colour);
}

void OptionsInput::OnStatusChanged()
{
    for (auto &overlay : keyOverlays_)
        RefreshKeyOverlay(overlay);
}

void OptionsInput::UpdateModal(const NodeId hoveredNode)
{
    const auto *overlay = VisibleKeyOverlay();
    if (overlay == nullptr)
        return;
    for (std::size_t rowIndex = overlay->firstRow; rowIndex < overlay->firstRow + overlay->rowCount; ++rowIndex)
    {
        auto &row = keyRows_[rowIndex];
        if (row.clear == nullptr)
            continue;
        const bool pointed = hoveredNode == row.button->Id() || hoveredNode == row.clear->Id();
        const bool clearable = row.assigned && captureRow_ != rowIndex;
        row.clear->SetVisible(pointed && clearable);
    }
}

void OptionsInput::HandleKey(const std::uint16_t virtualKey)
{
    if (captureRow_)
        CaptureKey(virtualKey);
    else
        CaptureRestartKey(virtualKey);
}

void OptionsInput::CaptureKey(std::uint16_t key)
{
    const auto &row = keyRows_.at(*captureRow_);
    auto candidate = context_->Settings().Values();
    const auto layout = std::ranges::find(inputLayouts_, row.mode, &ModeInputLayout::modeId);
    auto resolved = ResolveSaved(*layout, candidate);
    const auto binding = std::ranges::find(resolved.bindings, row.binding, &ModeInputBinding::id);
    binding->keys[row.slot] = key;
    auto &savedKeys = candidate.modeKeys[row.mode];
    savedKeys[row.binding] = binding->keys;
    UnassignKeyElsewhere(resolved, savedKeys, key, row.binding, row.slot);
    // OptionSettings still rejects reserved keys and any key the layout cannot leave unassigned.
    if (context_->Save(candidate))
        captureRow_.reset();
    RefreshKeyControls();
    context_->RefreshStatus();
}

void OptionsInput::CancelKeyboardEdit()
{
    captureRow_.reset();
    capturingRestartKey_ = false;
    if (!keyRows_.empty())
        RefreshKeyControls();
}

void OptionsInput::StartCapture(const std::size_t row)
{
    context_->CancelKeyboardEdit();
    captureRow_ = row;
    RefreshKeyControls();
}

bool OptionsInput::ProcessAction(const Action &action)
{
    if (action.Type() != ActionType::Clicked)
        return false;
    if (auto *overlay = VisibleKeyOverlay())
        return ProcessOverlayAction(*overlay, action);
    for (auto &overlay : keyOverlays_)
        if (action.source == overlay.open->Id())
        {
            ShowKeyOverlay(overlay);
            return true;
        }
    if (action.source == restartKeyButton_->Id())
    {
        context_->CancelKeyboardEdit();
        capturingRestartKey_ = true;
        RefreshRestartKeyControl();
        return true;
    }
    for (std::size_t i = 0; i < keyRows_.size(); ++i)
        if (action.source == keyRows_[i].button->Id())
        {
            StartCapture(i);
            return true;
        }
    return false;
}

bool OptionsInput::ProcessDismissed(const Action &action)
{
    const bool ours = std::ranges::any_of(keyOverlays_, [&action](const KeyOverlay &overlay) {
        return overlay.modal->WasDismissed(action);
    });
    if (ours)
        context_->CancelKeyboardEdit();
    return ours;
}

bool OptionsInput::ProcessOverlayAction(KeyOverlay &overlay, const Action &action)
{
    if (action.source == overlay.close->Id())
    {
        context_->CancelKeyboardEdit();
        HideKeyOverlays();
        context_->InvalidateHitTest();
        return true;
    }
    // The panel admits only nodes inside the visible modal, so every click here belongs to it.
    for (std::size_t i = 0; i < keyRows_.size(); ++i)
    {
        if (keyRows_[i].clear && action.source == keyRows_[i].clear->Id())
        {
            captureRow_ = i;
            CaptureKey(0);
            keyRows_[i].clear->SetVisible(false);
            return true;
        }
        if (action.source == keyRows_[i].button->Id())
        {
            StartCapture(i);
            return true;
        }
    }
    return true;
}

void OptionsInput::Shutdown() noexcept
{
    keyRows_.clear();
    keyOverlays_.clear();
    modeLabels_.clear();
    inputLayouts_.clear();
    captureRow_.reset();
    restartKeyLabel_.Reset();
    restartKeyButton_.Reset();
    capturingRestartKey_ = false;
}
