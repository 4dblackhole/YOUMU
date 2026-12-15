#include "SongFilterPanel.h"
#include "SongSelectionText.h"
#include "Presentation/UiKit.h"
#include "Presentation/DisplayText.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <set>
#include <utility>

using namespace PhantomCore;
using namespace ui_modal;

namespace
{
    // Body geometry (popups.css Song filters, a switch added before each row name).
    constexpr float Width = 560, RowTop = 80, RowPitch = 48, RowHeight = 40, SwitchLeft = 0, RowGap = 8;
    constexpr float MinimumLeft = 156, MinimumWidth = 164, MaximumLeft = 344, MaximumWidth = 168, HeadTop = 56;
    constexpr float BodyHeight = RowTop + RowPitch * static_cast<float>(SongFilterRowCount - 1) + RowHeight;
    constexpr std::array RowKeys{"SongFilter.notes", "SongFilter.bpm", "SongFilter.judgeLevel", "SongFilter.difficulty",
                                 "SongFilter.hp", "SongFilter.length", "SongFilter.tag"};
    static_assert(RowKeys.size() == SongFilterRowCount);
    constexpr auto FieldFill = ui_colors::Rgb(0xFFFFFF, .74F);

    [[nodiscard]] float RowY(const std::size_t row) noexcept
    {
        return RowTop + RowPitch * static_cast<float>(row);
    }
    // Lower bounds of JudgeLevel and HP show their legal range as placeholders.
    [[nodiscard]] std::wstring_view Placeholder(const std::size_t field) noexcept
    {
        const auto row = static_cast<SongFilterRow>(field / 2);
        const bool levelRow = row == SongFilterRow::JudgeLevel || row == SongFilterRow::Hp;
        if (!levelRow)
            return {};
        return field % 2 == 0 ? L"1" : L"100";
    }
    // The text key that tells each filter error; None has none.
    constexpr std::array<std::pair<SongFilterError, const char *>, 7> ErrorKeys{{
        {SongFilterError::Notes, "SongFilter.invalidNotes"},
        {SongFilterError::Bpm, "SongFilter.invalidBpm"},
        {SongFilterError::JudgeLevel, "SongFilter.invalidJudgeLevel"},
        {SongFilterError::Difficulty, "SongFilter.invalidDifficulty"},
        {SongFilterError::Hp, "SongFilter.invalidHp"},
        {SongFilterError::Length, "SongFilter.invalidLength"},
        {SongFilterError::ReversedRange, "SongFilter.reversedRange"},
    }};
    [[nodiscard]] const char *ErrorKey(const SongFilterError error) noexcept
    {
        const auto found = std::ranges::find(ErrorKeys, error, &std::pair<SongFilterError, const char *>::first);
        return found == ErrorKeys.end() ? nullptr : found->second;
    }
} // namespace

void SongFilterPanel::Initialize(Visual2DCanvas &canvas, const TextCatalog &texts, const SkinSetSelection &skin,
                                 ScreenVisual2DManager *visuals)
{
    canvas_ = canvas;
    texts_ = texts;
    modal_.emplace(canvas, skin, *theme_,
                   UiModal::Setup{"SongFilter", Width, true, true, Borrowed<ScreenVisual2DManager>(visuals)});
    auto &body = modal_->Body();
    modeLabel_ = CreateText(theme_->Fonts(), body, "SongFilter.ModeLabel", 13, 600, Ink);
    mode_ = ui_kit::Dropdown(theme_->FormDropdown(), body, {}, {}, "SongFilter.Mode");
    mode_->SetZIndex(20);
    VisualStyle field{};
    field.normal = field.disabled = FieldFill;
    field.hovered = field.pressed = ui_colors::White;
    mode_->GetComponent<SpriteVisualComponent>()->SetStyle(field);
    minimum_ = CreateText(theme_->Fonts(), body, "SongFilter.Minimum", 13, 700, Caption);
    maximum_ = CreateText(theme_->Fonts(), body, "SongFilter.Maximum", 13, 700, Caption);
    for (std::size_t row = 0; row < SongFilterRowCount; ++row)
    {
        // The switch is its whole row up to the fields: a press on the row's name turns it too.
        switches_[row] = ui_kit::Switch(theme_->RowSwitch(), body, {}, "SongFilter.Switch." + std::to_string(row));
        if (row < SongFilterRangeCount)
        {
            dashes_[row] = CreateText(theme_->Fonts(), body, "SongFilter.Dash." + std::to_string(row), 14, 400,
                                      Caption);
            SetText(theme_->Fonts(), *dashes_[row], L"–");
            dashes_[row]->GetComponent<TextVisualComponent>()->SetHorizontalAlignment(TextAlignment::Center);
        }
    }
    for (std::size_t i = 0; i < fields_.size(); ++i)
    {
        fields_[i] = CreateField(*theme_, body, "SongFilter.Field." + std::to_string(i), IsNumberField(i));
        FieldInput(*fields_[i]).SetPlaceholder(std::wstring(Placeholder(i)));
    }
    RefreshTexts();
    Layout();
}

bool SongFilterPanel::RowAvailable(const std::size_t row) const noexcept
{
    return row != static_cast<std::size_t>(SongFilterRow::Difficulty) || difficultyAvailable_;
}

void SongFilterPanel::Open(const SongFilter &filter, const SongCatalogLoadResult &catalog)
{
    draft_ = FormatSongFilter(filter);
    error_ = SongFilterError::None;
    applied_.reset();
    difficultyAvailable_ = false;
    std::set<std::string> modes;
    if (filter.mode)
        modes.insert(*filter.mode);
    for (const auto &song : catalog.songs)
        for (const auto &entry : song.patterns)
        {
            if (!entry.pattern.mode.empty())
                modes.insert(entry.pattern.mode);
            if (entry.calculatedDifficulty && std::isfinite(*entry.calculatedDifficulty))
                difficultyAvailable_ = true;
        }
    modes_ = {std::nullopt};
    modes_.insert(modes_.end(), modes.begin(), modes.end());
    modal_->SetVisible(true);
    RefreshTexts();
    RefreshValues();
    Layout();
}

// Hiding the modal hides its fields; the Scene's keyboard router then drops a field's focus.
void SongFilterPanel::Close() noexcept
{
    if (mode_.Get())
        ui_kit::DropdownOf(*mode_).Close();
    if (modal_)
        modal_->SetVisible(false);
}

void SongFilterPanel::Shutdown() noexcept
{
    Close();
    // The node borrows end before the dialog destroys the nodes.
    modeLabel_.Reset();
    mode_.Reset();
    minimum_.Reset();
    maximum_.Reset();
    for (auto &node : switches_)
        node.Reset();
    for (auto &node : dashes_)
        node.Reset();
    for (auto &node : fields_)
        node.Reset();
    modal_.reset();
    canvas_.Reset();
    texts_.Reset();
    mode_.Reset();
}

void SongFilterPanel::SetViewport(std::uint32_t, const std::uint32_t height)
{
    height_ = height;
    if (canvas_.Get())
        Layout();
}

void SongFilterPanel::Layout()
{
    if (!canvas_ || height_ == 0)
        return;
    modal_->Layout(BodyHeight);
    const float h = BodyHeight;
    Place(*modeLabel_, {0, 11, 140, 18}, h);
    Place(*mode_, {MinimumLeft, 0, MaximumLeft + MaximumWidth - MinimumLeft, RowHeight}, h);
    Place(*minimum_, {MinimumLeft, HeadTop, MinimumWidth, 16}, h);
    Place(*maximum_, {MaximumLeft, HeadTop, MaximumWidth, 16}, h);
    for (std::size_t row = 0; row < SongFilterRowCount; ++row)
    {
        const float top = RowY(row);
        Place(*switches_[row], {SwitchLeft, top, MinimumLeft - RowGap - SwitchLeft, RowHeight}, h);
        if (row == static_cast<std::size_t>(SongFilterRow::Tag))
        {
            PlaceField(*fields_.back(), {MinimumLeft, top, MaximumLeft + MaximumWidth - MinimumLeft, RowHeight}, h);
            continue;
        }
        PlaceField(*fields_[row * 2], {MinimumLeft, top, MinimumWidth, RowHeight}, h);
        Place(*dashes_[row], {MinimumLeft + MinimumWidth, top, MaximumLeft - MinimumLeft - MinimumWidth, RowHeight}, h);
        PlaceField(*fields_[row * 2 + 1], {MaximumLeft, top, MaximumWidth, RowHeight}, h);
    }
    RefreshRows();
}

void SongFilterPanel::RefreshTexts()
{
    if (!canvas_ || !modeLabel_)
        return;
    modal_->SetTexts(texts_->Get("SongFilter.title"), texts_->Get("SongFilter.reset"), texts_->Get("SongFilter.cancel"),
                    texts_->Get("SongFilter.apply"));
    SetText(theme_->Fonts(), *modeLabel_, texts_->Get("SongFilter.mode"));
    SetText(theme_->Fonts(), *minimum_, texts_->Get("SongFilter.minimum"));
    SetText(theme_->Fonts(), *maximum_, texts_->Get("SongFilter.maximum"));
    for (std::size_t row = 0; row < SongFilterRowCount; ++row)
        ui_kit::SwitchOf(*switches_[row]).SetCaption(std::wstring(texts_->Get(RowKeys[row])));
    std::vector<std::wstring> items;
    items.push_back(std::wstring{texts_->Get("SongFilter.allModes")});
    for (std::size_t i = 1; i < modes_.size(); ++i)
        items.push_back(song_select::DecodeDisplayText(*modes_[i]));
    auto &combo = ui_kit::DropdownOf(*mode_);
    combo.SetItems(std::move(items));
    const auto selected = std::ranges::find(modes_, draft_.mode);
    combo.SetSelectedIndex(selected == modes_.end() ? 0 : static_cast<std::size_t>(selected - modes_.begin()));
    const char *error = ErrorKey(error_);
    modal_->SetStatus(error ? texts_->Get(error) : std::wstring_view{});
    if (IsVisible())
        Layout();
}

void SongFilterPanel::RefreshValues()
{
    for (std::size_t i = 0; i < fields_.size(); ++i)
    {
        const auto &value = i + 1 == fields_.size() ? draft_.tag : draft_.values[i];
        const bool available = RowAvailable(i / 2);
        SetFieldText(*fields_[i], available ? std::wstring_view{value} : display_text::NoValue);
    }
    RefreshRows();
}

void SongFilterPanel::RefreshRows()
{
    for (std::size_t row = 0; row < SongFilterRowCount; ++row)
    {
        const auto filterRow = static_cast<SongFilterRow>(row);
        const bool available = RowAvailable(row);
        // A row the mode cannot filter names itself in the caption colour; one without a value only takes no press.
        auto &control = ui_kit::SwitchOf(*switches_[row]);
        SwitchStyle look = theme_->RowSwitch();
        if (!available)
        {
            look.caption.color = Caption;
            look.disabledCaption = Caption;
        }
        control.SetStyle(std::move(look));
        ui_kit::ShowSwitch(*switches_[row], draft_.IsRowOn(filterRow), available && draft_.HasValue(filterRow));
    }
    for (std::size_t i = 0; i < fields_.size(); ++i)
        StyleField(*fields_[i], RowAvailable(i / 2));
}

void SongFilterPanel::SynchronizeText()
{
    bool changed = false;
    for (std::size_t i = 0; i < fields_.size(); ++i)
    {
        if (!RowAvailable(i / 2))
            continue;
        const bool tag = i + 1 == fields_.size();
        const std::wstring_view text = FieldInput(*fields_[i]).Text();
        if (text == (tag ? draft_.tag : draft_.values[i]))
            continue;
        if (tag)
            draft_.SetTag(std::wstring(text));
        else
            draft_.SetValue(i, std::wstring(text));
        changed = true;
    }
    if (changed)
        RefreshRows();
}

void SongFilterPanel::TryApply()
{
    SynchronizeText();
    SongFilter filter;
    error_ = ParseSongFilter(draft_, filter);
    if (error_ == SongFilterError::None)
    {
        applied_ = std::move(filter);
        Close();
        return;
    }
    RefreshTexts();
}

void SongFilterPanel::Reset()
{
    draft_ = {};
    error_ = SongFilterError::None;
    RefreshValues();
    RefreshTexts();
}

bool SongFilterPanel::ProcessAction(const Action &action)
{
    if (!IsVisible())
        return false;
    const auto selected = action.SelectedIndex();
    if (selected && action.source == mode_->Id())
    {
        if (*selected < modes_.size())
            draft_.mode = modes_[*selected];
        return true;
    }
    if (const auto request = FieldRequestOf(fields_, action))
    {
        if (*request == FieldRequest::Apply)
            TryApply();
        else if (*request == FieldRequest::Close)
            Close();
        return true;
    }
    for (std::size_t row = 0; row < SongFilterRowCount; ++row)
        if (action.source == switches_[row]->Id())
        {
            SynchronizeText();
            // The switch turned itself over; the draft decides, and the switch shows the draft again.
            static_cast<void>(draft_.ToggleRow(static_cast<SongFilterRow>(row)));
            RefreshRows();
            return true;
        }
    if (action.Type() != ActionType::Clicked)
        return false;
    if (modal_->IsPrimary(action.source))
    {
        TryApply();
        return true;
    }
    if (modal_->IsClose(action.source) || modal_->IsCancel(action.source))
    {
        Close();
        return true;
    }
    if (modal_->IsReset(action.source))
    {
        Reset();
        return true;
    }
    return false;
}

void SongFilterPanel::ProcessInput(const InputState &input, const KeyboardResult &keys)
{
    if (!IsVisible())
        return;
    SynchronizeText();
    RefreshRows();
    // Esc and Enter are the Cancel and Apply buttons' clicks.
    if (const auto click = modal_->KeyClick(input, keys))
        static_cast<void>(ProcessAction(*click));
}

std::optional<SongFilter> SongFilterPanel::TakeApplied()
{
    return std::exchange(applied_, std::nullopt);
}
