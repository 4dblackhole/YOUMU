#include "OptionsSongFolders.h"
#include "OptionsPanelStyle.h"
#include <algorithm>
#include <array>
#include <format>
#include <utility>

using namespace PhantomCore;

using namespace options_ui;

namespace
{
    // The frame is the line around the rows and, showing through the gap under each, between them.
    constexpr float Line = 1, RowHeight = 52, RowPitch = RowHeight + Line;
    constexpr float ButtonsGap = 8, ButtonHeight = 32, AddWidth = 96, ArrowWidth = 36;
    constexpr float StarSize = 18, StarBox = 38, IconButtonSize = 28, EditIcon = 15, RemoveIcon = 12, RowPadding = 4;
    constexpr float TextLeft = StarBox;
    constexpr float RowWidth = FieldWidth - 2 * Line;
    constexpr float TextWidth = RowWidth - TextLeft - 2 * IconButtonSize - RowPadding;
    constexpr float NameTop = 9, NameHeight = 18, PlaceTop = 28, PlaceHeight = 14, NameSize = 14, PlaceSize = 11;
    constexpr auto RowColor = ui_colors::Rgb(0xFCFDFF), RowHover = ui_colors::Rgb(0xFFFFFF);
    constexpr auto RowChosen = ui_colors::Rgb(0xDCE9FB), StarOff = ui_colors::Rgb(0xC3D2E8);
    constexpr float DisabledShare = .35F;

    // A square button of a row, `left` from the row's left edge.
    [[nodiscard]] Visual2DNode &RowButton(OptionsContext &context, Visual2DNode &row, const float left, std::string name)
    {
        constexpr float ButtonTop = (RowHeight - IconButtonSize) / 2;
        return ui_kit::Button(context.Theme().GhostButton(), row, {left, ButtonTop, IconButtonSize, IconButtonSize}, L"",
                              std::move(name));
    }
    // An icon in the middle of a button.
    [[nodiscard]] Visual2DNode &MiddleIcon(OptionsContext &context, Visual2DNode &button, const float size, std::string key,
                                           const Color tint)
    {
        const auto room = button.NodeSize();
        return context.CreateIcon(button, {(room.width - size) / 2, (room.height - size) / 2, size, size}, std::move(key),
                                  tint, "Icon");
    }
    // Switches a button and shows it on its icon, which has no disabled colour of its own.
    void ShowEnabled(Visual2DNode &button, Visual2DNode &icon, const Color tint, const bool enabled)
    {
        button.SetEnabled(enabled);
        TintIcon(icon, enabled ? tint : ui_colors::Faded(tint, DisabledShare));
    }

    void ShowCut(const UiFonts &fonts, Visual2DNode &label, const std::wstring_view text, const float size,
                 const Color color)
    {
        SetCaption(fonts, label, ShortenText(text, size, TextWidth));
        ui_node::Require<TextVisualComponent>(label).SetTextColor(color);
    }
} // namespace

std::size_t OptionsSongFolders::ShownRows(const std::size_t folders) noexcept
{
    return std::min(folders, VisibleRows);
}

float OptionsSongFolders::ControlHeight() const
{
    return RowPitch * static_cast<float>(ShownRows(Folders().All().size())) + Line + ButtonsGap + ButtonHeight;
}

ScrollViewComponent &OptionsSongFolders::View() const
{
    return ui_kit::View(*view_);
}

void OptionsSongFolders::Create(const float top)
{
    top_ = top;
    auto &content = context_.Content();
    label_ = CreateFieldLabel(context_.Fonts(), content, top, "Options.SongFolders.Label");
    frame_ = CreateSprite(content, {}, {}, "Options.SongFolders.Frame");
    SetPanelColor(*frame_, FieldLineColor);
    view_ = ui_kit::ScrollView(*frame_, {}, ScrollAxis::Vertical, RowPitch, "Options.SongFolders.List");
    static_cast<void>(ui_kit::Scrollbar(context_.Theme(), *view_, {}, "Options.SongFolders.Scrollbar"));
    CreateButtons();
    dialog_ = std::make_unique<SongFolderDialog>(context_);
    Place();
}

void OptionsSongFolders::CreateButtons()
{
    auto &content = context_.Content();
    const auto button = [&content](const std::string &name, const float width) {
        auto &node = CreateButton(content, {0, 0, width, ButtonHeight}, L"", name);
        SetColors(node, ui_colors::Rgb(0xFFFFFF, .72F), FieldHoverColor, FieldPressedColor, FieldDisabledColor);
        AddOutline(node);
        return Borrowed<Visual2DNode>(node);
    };
    add_ = button("Options.SongFolders.Add", AddWidth);
    up_ = button("Options.SongFolders.Up", ArrowWidth);
    down_ = button("Options.SongFolders.Down", ArrowWidth);
    StyleCaption(context_.Fonts(), ui_node::Require<TextVisualComponent>(*add_), 13, 800, ui_colors::theme::BrandText,
                 TextAlignment::Center);
    constexpr float Icon = 14;
    addIcon_ = context_.CreateIcon(*add_, {22, (ButtonHeight - Icon) / 2, Icon, Icon}, "Icons.plus",
                                   ui_colors::theme::BrandText, "Icon");
    upIcon_ = MiddleIcon(context_, *up_, Icon, "Icons.chev-up", ui_colors::theme::BrandText);
    downIcon_ = MiddleIcon(context_, *down_, Icon, "Icons.chev-down", ui_colors::theme::BrandText);
}

void OptionsSongFolders::Place()
{
    const float height = context_.ContentHeight();
    const auto shown = static_cast<float>(ShownRows(Folders().All().size()));
    const float listHeight = RowPitch * shown + Line, listTop = top_ + ControlOffset;
    label_->SetBounds(TopLeft({ContentLeft, top_, FieldWidth, LabelHeight}, height));
    frame_->SetBounds(TopLeft({ContentLeft, listTop, FieldWidth, listHeight}, height));
    view_->SetBounds({Line, Line, RowWidth, listHeight - 2 * Line});
    const float buttonsTop = listTop + listHeight + ButtonsGap;
    add_->SetBounds(TopLeft({ContentLeft, buttonsTop, AddWidth, ButtonHeight}, height));
    const float right = ContentLeft + FieldWidth;
    down_->SetBounds(TopLeft({right - ArrowWidth, buttonsTop, ArrowWidth, ButtonHeight}, height));
    up_->SetBounds(TopLeft({right - 2 * ArrowWidth - ButtonsGap, buttonsTop, ArrowWidth, ButtonHeight}, height));
    PlaceRows();
}

void OptionsSongFolders::PlaceRows()
{
    auto &view = View();
    // The view's content node is as tall as the view: rows past it stand below zero.
    const float height = view_->NodeSize().height;
    view.SetViewportLength(height);
    view.SetContentLength(RowPitch * static_cast<float>(Folders().All().size()) - Line);
    for (std::size_t index = 0; index < rows_.size(); ++index)
        rows_[index].box->SetBounds(TopLeft({0, RowPitch * static_cast<float>(index), RowWidth, RowHeight}, height));
    const float thickness = context_.Theme().Scrollbar(ScrollAxis::Vertical).thickness;
    for (const auto &child : view_->Children())
        if (child->Name() == "Options.SongFolders.Scrollbar")
            child->SetBounds({RowWidth - thickness, 0, thickness, height});
}

void OptionsSongFolders::CreateRow()
{
    const auto &fonts = context_.Fonts();
    const auto name = "Options.SongFolders.Row." + std::to_string(rows_.size());
    Row row;
    row.box = CreateButton(View().Content(), {0, 0, RowWidth, RowHeight}, L"", name);
    row.star = ui_kit::Button(context_.Theme().GhostButton(), *row.box, {0, 0, StarBox, RowHeight}, L"", name + ".Star");
    row.starIcon = MiddleIcon(context_, *row.star, StarSize, "Icons.star", StarOff);
    row.name = CreateCaption(fonts, *row.box, {TextLeft, NameTop, TextWidth, NameHeight}, NameSize, 700, HeadingColor,
                             name + ".Name");
    row.place = CreateCaption(fonts, *row.box, {TextLeft, PlaceTop, TextWidth, PlaceHeight}, PlaceSize, 600,
                              ui_colors::theme::Caption, name + ".Place");
    constexpr float RemoveLeft = RowWidth - RowPadding - IconButtonSize;
    row.edit = RowButton(context_, *row.box, RemoveLeft - IconButtonSize, name + ".Edit");
    static_cast<void>(MiddleIcon(context_, *row.edit, EditIcon, "Icons.pencil", ui_colors::theme::Caption));
    row.remove = RowButton(context_, *row.box, RemoveLeft, name + ".Remove");
    row.removeIcon = MiddleIcon(context_, *row.remove, RemoveIcon, "Icons.x", ui_colors::theme::Caption);
    rows_.push_back(std::move(row));
}

void OptionsSongFolders::Refresh()
{
    if (frame_ == nullptr)
        return;
    const auto &texts = context_.Texts();
    const auto count = Folders().All().size();
    SetCaption(context_.Fonts(), *label_, std::wstring(texts.Get("Options.songsFolders")));
    // The caption leaves the plus its place.
    SetCaption(context_.Fonts(), *add_, std::wstring(texts.Get("Options.addFolder")));
    ui_node::Require<TextVisualComponent>(*add_).SetContentBounds({18, 0, AddWidth - 18, ButtonHeight});
    while (rows_.size() < count)
        CreateRow();
    if (chosen_ && *chosen_ >= count)
        chosen_.reset();
    Place();
    for (std::size_t index = 0; index < rows_.size(); ++index)
        ShowRow(index);
    ShowEnabled(*add_, *addIcon_, ui_colors::theme::BrandText, count < SongFolders::MaximumFolders);
    ShowArrows();
    dialog_->RefreshTexts();
}

void OptionsSongFolders::ShowRow(const std::size_t index)
{
    const auto &row = rows_[index];
    const auto &folders = Folders();
    const bool used = index < folders.All().size();
    row.box->SetVisible(used);
    if (!used)
        return;
    const auto &folder = folders.All()[index];
    const auto place = context_.Settings().SongPlaces().Resolve(folder.path);
    const bool missing = std::ranges::find(context_.MissingSongsFolders(), place) != context_.MissingSongsFolders().end();
    const auto background = chosen_ == index ? RowChosen : RowColor;
    SetColors(*row.box, background, chosen_ == index ? RowChosen : RowHover, RowChosen, background);
    row.star->SetVisible(folders.TakesNewSongs(index));
    TintIcon(*row.starIcon, folders.ImportIndex() == index ? ui_colors::theme::Sun : StarOff);
    const auto &fonts = context_.Fonts();
    ShowCut(fonts, *row.name, folder.name, NameSize,
            missing ? ui_colors::Faded(HeadingColor, .5F) : HeadingColor);
    const auto shown = place.wstring();
    if (missing)
    {
        // The words after the place stay whole; the place gives way.
        const std::wstring words(context_.Texts().Get("Options.folderMissing"));
        const float room = TextWidth - EstimateTextWidth(words, PlaceSize);
        ShowCut(fonts, *row.place, ShortenText(shown, PlaceSize, room) + words, PlaceSize, ui_colors::theme::Danger);
    }
    else
        ShowCut(fonts, *row.place, shown, PlaceSize, ui_colors::theme::Caption);
    // The game's own folder alone comes back when it is removed, so there is nothing to remove.
    ShowEnabled(*row.remove, *row.removeIcon, ui_colors::theme::Caption, folders != SongFolders{});
}

void OptionsSongFolders::ShowArrows()
{
    ShowEnabled(*up_, *upIcon_, ui_colors::theme::BrandText, chosen_ && *chosen_ > 0);
    ShowEnabled(*down_, *downIcon_, ui_colors::theme::BrandText, chosen_ && *chosen_ + 1 < Folders().All().size());
}

bool OptionsSongFolders::ProcessAction(const Action &action)
{
    if (dialog_->IsOpen())
    {
        const bool handled = dialog_->ProcessAction(action);
        FollowDialog();
        return handled;
    }
    if (action.Type() != ActionType::Clicked)
        return false;
    if (action.source == add_->Id())
        dialog_->Open(std::nullopt);
    else if (action.source == up_->Id())
        MoveChosen(-1);
    else if (action.source == down_->Id())
        MoveChosen(1);
    else
    {
        for (std::size_t index = 0; index < Folders().All().size(); ++index)
            if (ProcessRow(index, action))
                return true;
        return false;
    }
    return true;
}

bool OptionsSongFolders::ProcessRow(const std::size_t index, const Action &action)
{
    const auto &row = rows_[index];
    if (action.source == row.star->Id())
    {
        auto folders = Folders();
        folders.SetImport(index);
        Save(folders);
    }
    else if (action.source == row.edit->Id())
    {
        Choose(index);
        dialog_->Open(index);
    }
    else if (action.source == row.remove->Id())
        Remove(index);
    else if (action.source == row.box->Id())
        Choose(index);
    else
        return false;
    return true;
}

void OptionsSongFolders::FollowDialog()
{
    if (const auto saved = dialog_->TakeSaved())
    {
        chosen_ = *saved;
        context_.FieldHeightsChanged();
        Refresh();
        Choose(chosen_);
        context_.RefreshStatus();
    }
    if (!dialog_->IsOpen())
        context_.InvalidateHitTest();
}

void OptionsSongFolders::Save(const SongFolders &folders)
{
    auto candidate = context_.Settings().Values();
    candidate.songFolders = folders;
    context_.Save(candidate);
    context_.FieldHeightsChanged();
    Refresh();
    context_.RefreshStatus();
}

void OptionsSongFolders::Remove(const std::size_t index)
{
    auto folders = Folders();
    folders.Remove(index);
    if (chosen_ == index)
        chosen_.reset();
    else if (chosen_ && *chosen_ > index)
        --*chosen_;
    Save(folders);
}

void OptionsSongFolders::MoveChosen(const int step)
{
    if (!chosen_)
        return;
    auto folders = Folders();
    folders.Move(*chosen_, step);
    chosen_ = static_cast<std::size_t>(static_cast<std::ptrdiff_t>(*chosen_) + step);
    Save(folders);
    Choose(chosen_);
}

void OptionsSongFolders::Choose(const std::optional<std::size_t> index)
{
    chosen_ = index;
    for (std::size_t row = 0; row < rows_.size(); ++row)
        ShowRow(row);
    ShowArrows();
    if (index)
    {
        const float begin = RowPitch * static_cast<float>(*index);
        static_cast<void>(View().ScrollToShow(begin, begin + RowHeight));
    }
    context_.InvalidateHitTest();
}

bool OptionsSongFolders::ScrollAt(const Point pointer, const float wheel)
{
    if (view_ == nullptr || !View().IsScrollable() || !view_->BoundsInCanvas().Contains(pointer))
        return false;
    static_cast<void>(View().ScrollBy(-wheel * View().WheelStep()));
    return true;
}

void OptionsSongFolders::Shutdown() noexcept
{
    dialog_.reset();
    rows_.clear();
    for (auto *node : {&label_, &frame_, &view_, &add_, &up_, &down_, &addIcon_, &upIcon_, &downIcon_})
        node->Reset();
}
