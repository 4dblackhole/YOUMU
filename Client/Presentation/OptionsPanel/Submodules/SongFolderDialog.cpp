#include "SongFolderDialog.h"
#include "OptionsPanelStyle.h"
#include <Windows.h>
#include <array>
#include <span>
#include <utility>

using namespace PhantomCore;

using namespace options_ui;

namespace
{
    constexpr float Width = 440, CaptionHeight = 18, FieldTop = 24, FieldGapBelow = 14;
    constexpr float BrowseWidth = 87, BrowseGap = 8, TextInset = 12;
    constexpr float PlaceTop = FieldTop + ControlHeight + FieldGapBelow;
    constexpr float BodyHeight = PlaceTop + FieldTop + ControlHeight;
    // The reason stands in the footer, left of Cancel, so the window keeps its size while the player types.
    constexpr float ErrorTop = BodyHeight + UiModal::FooterGap + 1 + UiModal::FooterPadding;
    constexpr float ErrorWidth = 180, ErrorSize = 13;

    // Why a folder is not taken, in SongFolderProblem's order. An empty name needs no words.
    constexpr std::array<std::string_view, 6> ProblemTexts{
        "", "Options.folderNameInvalid", "Options.folderNameTaken",
        "Options.folderPlaceInvalid", "Options.folderPlaceTaken", "Options.folderTooMany"};
    static_assert(ProblemTexts.size() == static_cast<std::size_t>(SongFolderProblem::TooMany) + 1);

    [[nodiscard]] bool IsConfirmOrCancelKeyActive(const InputState &input)
    {
        if (input.IsKeyDown(VK_RETURN) || input.IsKeyDown(VK_ESCAPE))
            return true;
        return input.WasKeyPressed(VK_RETURN) || input.WasKeyPressed(VK_ESCAPE);
    }
} // namespace

SongFolderDialog::SongFolderDialog(OptionsContext &context)
    : context_(context), modal_(context.Canvas(), context.Skin(), context.Theme(),
                                {"Options.SongFolder", Width, true, true,
                                 Borrowed<ScreenVisual2DManager>(context.Visuals()), false})
{
    auto &body = modal_.Body();
    const auto &fonts = context_->Fonts();
    nameCaption_ = ui_modal::CreateText(fonts, body, "Options.SongFolder.NameCaption", 13, 600, LabelColor);
    name_ = ui_modal::CreateField(context_->Theme(), body, "Options.SongFolder.Name", false);
    ui_modal::FieldInput(*name_).SetRules({.maxLength = SongFolders::MaximumNameLength, .allowedCharacters = {}});
    placeCaption_ = ui_modal::CreateText(fonts, body, "Options.SongFolder.PlaceCaption", 13, 600, LabelColor);
    // The box shows the place and opens the Windows dialog like Browse.
    place_ = CreateButton(body, {0, 0, 1, 1}, L"", "Options.SongFolder.Place");
    browse_ = ui_kit::Button(context_->Theme().SecondaryButton(), body, {}, L"", "Options.SongFolder.Browse");
    error_ = ui_modal::CreateText(fonts, body, "Options.SongFolder.Error", ErrorSize, 700, ui_colors::theme::Danger);
    Layout();
    StyleFieldButton(fonts, *place_, false);
    AddFieldLine(body, *place_, "Options.SongFolder.PlaceLine");
    AddOutline(*browse_);
}

void SongFolderDialog::Layout()
{
    modal_.Layout(BodyHeight);
    const float width = modal_.BodyWidth();
    ui_modal::Place(*nameCaption_, {0, 0, width, CaptionHeight}, BodyHeight);
    ui_modal::PlaceField(*name_, {0, FieldTop, width, ControlHeight}, BodyHeight);
    ui_modal::Place(*placeCaption_, {0, PlaceTop, width, CaptionHeight}, BodyHeight);
    const float placeWidth = width - BrowseWidth - BrowseGap;
    ui_modal::Place(*place_, {0, PlaceTop + FieldTop, placeWidth, ControlHeight}, BodyHeight);
    ui_modal::Place(*browse_, {placeWidth + BrowseGap, PlaceTop + FieldTop, BrowseWidth, ControlHeight}, BodyHeight);
    ui_modal::Place(*error_, {0, ErrorTop, ErrorWidth, UiModal::ButtonHeight}, BodyHeight);
}

void SongFolderDialog::RefreshTexts()
{
    const auto &texts = context_->Texts();
    const auto &fonts = context_->Fonts();
    modal_.SetTexts(texts.Get("Options.songsFolder"), L"", texts.Get("Options.folderCancel"), texts.Get("Options.folderOk"));
    ui_modal::SetText(fonts, *nameCaption_, texts.Get("Options.folderName"));
    ui_modal::SetText(fonts, *placeCaption_, texts.Get("Options.folderPlace"));
    ui_modal::SetText(fonts, *browse_, texts.Get("Options.browse"));
    if (IsOpen())
        ShowProblem();
}

const Visual2DNode *SongFolderDialog::Panel() const noexcept
{
    return IsOpen() ? modal_.Body().Parent() : nullptr;
}

void SongFolderDialog::Open(const std::optional<std::size_t> index)
{
    index_ = index;
    saved_.reset();
    path_.reset();
    waitRelease_ = false;
    std::wstring name;
    if (index_)
    {
        const auto &folder = context_->Settings().Values().songFolders.All()[*index_];
        name = folder.name;
        path_ = folder.path;
    }
    ui_modal::SetFieldText(*name_, name);
    RefreshTexts();
    ShowPlace();
    ShowProblem();
    Layout();
    modal_.SetVisible(true);
    ui_modal::StyleField(*name_, true);
    RequestFocus();
}

void SongFolderDialog::Close() noexcept
{
    modal_.SetVisible(false);
    focusRequest_.reset();
}

void SongFolderDialog::RequestFocus() noexcept
{
    focusRequest_ = ui_modal::FieldInput(*name_).Owner().Id();
}

std::optional<NodeId> SongFolderDialog::TakeFocusRequest() noexcept
{
    return std::exchange(focusRequest_, std::nullopt);
}

std::optional<std::size_t> SongFolderDialog::TakeSaved() noexcept
{
    return std::exchange(saved_, std::nullopt);
}

std::wstring SongFolderDialog::Name() const
{
    return std::wstring(ui_modal::FieldInput(*name_).Text());
}

std::optional<SongFolderDialog::Draft> SongFolderDialog::Try() const
{
    if (!path_)
        return std::nullopt;
    Draft draft{context_->Settings().Values().songFolders, std::nullopt};
    const auto places = context_->Settings().SongPlaces();
    draft.problem = index_ ? draft.folders.Replace(*index_, {Name(), *path_}, places)
                           : draft.folders.Add({Name(), *path_}, places);
    return draft;
}

void SongFolderDialog::ShowPlace()
{
    const auto shown = path_ ? context_->Settings().SongPlaces().Resolve(*path_).wstring() : std::wstring{};
    const float room = place_->NodeSize().width - 2 * TextInset;
    auto &text = ui_node::Require<TextVisualComponent>(*place_);
    SetCaption(context_->Fonts(), *place_, ShortenText(shown, text.FontSize(), room));
}

void SongFolderDialog::ShowProblem()
{
    const auto draft = Try();
    const auto key = draft && draft->problem ? ProblemTexts[static_cast<std::size_t>(*draft->problem)] : std::string_view{};
    ShowError(key.empty() ? std::wstring_view{} : context_->Texts().Get(key));
    modal_.SetPrimaryEnabled(draft && !draft->problem);
}

void SongFolderDialog::ShowError(const std::wstring_view text)
{
    ui_modal::SetText(context_->Fonts(), *error_, WrapText(text, ErrorSize, ErrorWidth));
}

void SongFolderDialog::Browse()
{
    const auto picked = context_->PickFolder(std::wstring(context_->Texts().Get("Options.songsFolder")));
    waitRelease_ = true;
    if (!picked)
        return;
    // A name that came from the last place follows the new one; a typed one stays.
    const auto name = Name();
    const bool follows = name.empty() || (path_ && name == SongFolders::NameFor(*path_));
    path_ = context_->Settings().SongPlaces().Stored(*picked);
    if (follows)
        ui_modal::SetFieldText(*name_, SongFolders::NameFor(*path_));
    ShowPlace();
    ShowProblem();
    RequestFocus();
}

void SongFolderDialog::Submit()
{
    auto draft = Try();
    if (!draft || draft->problem)
        return;
    auto candidate = context_->Settings().Values();
    candidate.songFolders = std::move(draft->folders);
    if (!context_->Save(candidate))
    {
        ShowError(WideText(context_->StatusDetail()));
        return;
    }
    saved_ = index_.value_or(candidate.songFolders.All().size() - 1);
    Close();
}

bool SongFolderDialog::ProcessAction(const Action &action)
{
    if (!IsOpen())
        return false;
    const std::array fields{name_};
    if (const auto request = ui_modal::FieldRequestOf(fields, action))
    {
        ui_modal::StyleField(*name_, true);
        if (action.Type() == ActionType::TextChanged)
            ShowProblem();
        if (*request == ui_modal::FieldRequest::Apply)
            Submit();
        else if (*request == ui_modal::FieldRequest::Close)
            Close();
        return true;
    }
    if (action.Type() != ActionType::Clicked || !modal_.Owns(action.source))
        return false;
    if (action.source == browse_->Id() || action.source == place_->Id())
        Browse();
    else if (modal_.IsPrimary(action.source))
        Submit();
    else if (modal_.IsCancel(action.source) || modal_.IsClose(action.source))
        Close();
    return true;
}

void SongFolderDialog::ProcessInput(const InputState &input, const KeyboardResult &keys)
{
    if (!IsOpen())
        return;
    if (waitRelease_)
    {
        waitRelease_ = IsConfirmOrCancelKeyActive(input);
        return;
    }
    if (const auto click = modal_.KeyClick(input, keys))
        static_cast<void>(ProcessAction(*click));
}
