#include "OptionsGeneral.h"
#include "OptionsPanelStyle.h"
#include <ShObjIdl.h>
#include <array>
#include <memory>
#include <wrl/client.h>

using namespace PhantomCore;

using namespace options_ui;
namespace
{
    // Songs: path box and Browse on one row; the default-folder text button below them.
    constexpr float PathWidth = 213, BrowseWidth = 87, ButtonHeight = 32;
    constexpr float SongsControlHeight = ControlHeight + 6 + ButtonHeight;
} // namespace

std::vector<float> OptionsGeneral::FieldHeights() const
{
    return {FieldHeight(ControlHeight), FieldHeight(SongsControlHeight)};
}

void OptionsGeneral::Create()
{
    CreateLanguageControls();
    CreateSongsControls();
}

void OptionsGeneral::CreateLanguageControls()
{
    std::vector<std::wstring> languageNames;
    for (const LanguageProfile &profile : context_.Texts().Languages())
        languageNames.emplace_back(profile.displayName);
    languageCombo_ = CreateComboField("Language", languageLabel_, std::move(languageNames));
}

void OptionsGeneral::CreateSongsControls()
{
    auto &content = context_.Content();
    const float contentHeight = context_.ContentHeight();
    const float top = context_.NextField(SongsControlHeight);
    const float controlTop = top + ControlOffset;
    songsLabel_ = CreateFieldLabel(context_.Fonts(), content, top, "Options.Songs.Label");
    songsField_ = CreateButton(content, TopLeft({ContentLeft, controlTop, PathWidth, ControlHeight}, contentHeight),
                               L"",
                                "Options.Songs.Folder");
    StyleFieldButton(context_.Fonts(), *songsField_, false);
    AddFieldLine(content, *songsField_, "Options.Songs.Line");
    songsBrowse_ = CreateButton(
        content, TopLeft({ContentLeft + FieldWidth - BrowseWidth, controlTop + 4, BrowseWidth, ButtonHeight},
                         contentHeight),
        L"", "Options.Songs.Browse");
    SetColors(*songsBrowse_, ui_colors::Rgb(0xFFFFFF, .72F), FieldHoverColor, FieldPressedColor, FieldDisabledColor);
    StyleCaption(context_.Fonts(), ui_node::Require<TextVisualComponent>(*songsBrowse_), 13, 800,
                 ui_colors::theme::BrandText,
                 TextAlignment::Center);
    AddFieldLine(content, *songsBrowse_, "Options.Songs.BrowseLine");
    songsDefault_ = CreateButton(
        content, TopLeft({ContentLeft, controlTop + ControlHeight + 6, 160, ButtonHeight}, contentHeight), L"",
        "Options.Songs.Default");
    SetColors(*songsDefault_, {1, 1, 1, 0}, ui_colors::Faded(ui_colors::theme::Brand, .06F),
              ui_colors::Faded(ui_colors::theme::Brand, .12F),
              {1, 1, 1, 0});
    auto &defaultText = ui_node::Require<TextVisualComponent>(*songsDefault_);
    StyleCaption(context_.Fonts(), defaultText, 13, 800, ui_colors::theme::BrandText);
    defaultText.SetContentBounds({12, 0, 160 - 24, ButtonHeight});
}

void OptionsGeneral::Refresh()
{
    auto &texts = context_.Texts();
    SetCaption(context_.Fonts(), *languageLabel_, std::wstring(Options(texts).language));
    auto &combo = ui_kit::DropdownOf(*languageCombo_);
    const auto languages = texts.Languages();
    for (std::size_t index = 0; index < languages.size(); ++index)
    {
        if (languages[index].language == texts.CurrentLanguage())
        {
            combo.SetSelectedIndex(index);
            break;
        }
    }
    RefreshSongsControls();
}

void OptionsGeneral::RefreshSongsControls()
{
    const auto &texts = context_.Texts();
    // With several folders the caption says which one the row changes.
    const bool several = context_.Settings().Values().songFolders.All().size() > 1;
    const auto label = texts.Get(several ? "Options.newSongsFolder" : "Options.songsFolder");
    const std::array values{std::pair{songsLabel_, std::wstring(label)},
                            std::pair{songsField_, context_.Settings().SongsRoot().wstring()},
                            std::pair{songsBrowse_, std::wstring(texts.Get("Options.browse"))},
                            std::pair{songsDefault_, std::wstring(texts.Get("Options.defaultSongsFolder"))}};
    for (const auto &[node, value] : values)
        SetCaption(context_.Fonts(), *node, value);
}

bool OptionsGeneral::ProcessAction(const Action &action)
{
    if (const auto selected = action.SelectedIndex(); selected && action.source == languageCombo_->Id())
        return SelectLanguage(*selected);
    if (action.Type() != ActionType::Clicked)
        return false;
    if (action.source == songsField_->Id() || action.source == songsBrowse_->Id())
    {
        context_.CancelKeyboardEdit();
        ChooseSongsFolder();
        return true;
    }
    if (action.source == songsDefault_->Id())
    {
        PlaceNewSongs({});
        return true;
    }
    return false;
}

bool OptionsGeneral::SelectLanguage(const std::size_t index)
{
    auto &texts = context_.Texts();
    const auto languages = texts.Languages();
    if (index >= languages.size())
        return false;
    auto candidate = context_.Settings().Values();
    candidate.language = languages[index].language;
    if (context_.Save(candidate))
        texts.SetLanguage(candidate.language);
    context_.RefreshTexts();
    return true;
}

void OptionsGeneral::ChooseSongsFolder()
{
    const auto apartment = ComApartment::TryEnter(COINIT_APARTMENTTHREADED);
    Microsoft::WRL::ComPtr<IFileOpenDialog> dialog;
    HRESULT result =
        CoCreateInstance(__uuidof(FileOpenDialog), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));
    if (SUCCEEDED(result))
        result = dialog->SetOptions(FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    if (SUCCEEDED(result))
        result = dialog->SetTitle(std::wstring(context_.Texts().Get("Options.songsFolder")).c_str());
    if (SUCCEEDED(result))
        result = dialog->Show(GetActiveWindow());
    if (result == HRESULT_FROM_WIN32(ERROR_CANCELLED))
        return;
    Microsoft::WRL::ComPtr<IShellItem> item;
    if (SUCCEEDED(result))
        result = dialog->GetResult(&item);
    PWSTR raw{};
    if (SUCCEEDED(result))
        result = item->GetDisplayName(SIGDN_FILESYSPATH, &raw);
    const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> path(raw, &CoTaskMemFree);
    if (FAILED(result) || !path)
    {
        context_.SetStatus(OptionsStatus::InvalidInput);
        context_.StatusDetail() = "Unable to select the Songs directory.";
        context_.RefreshStatus();
        return;
    }
    PlaceNewSongs(path.get());
}

void OptionsGeneral::PlaceNewSongs(std::filesystem::path path)
{
    auto candidate = context_.Settings().Values();
    if (const auto problem = candidate.songFolders.PlaceImport(std::move(path), context_.Settings().SongPlaces()))
    {
        context_.SetStatus(OptionsStatus::InvalidInput);
        context_.StatusDetail() = SongFolderProblemText(*problem);
    }
    else
        context_.Save(candidate);
    RefreshSongsControls();
    context_.RefreshStatus();
}

void OptionsGeneral::AppendCombos(std::vector<Visual2DNode *> &combos) const
{
    combos.push_back(languageCombo_.Get());
}

void OptionsGeneral::Shutdown() noexcept
{
    languageLabel_.Reset();
    languageCombo_.Reset();
    songsLabel_.Reset();
    songsField_.Reset();
    songsBrowse_.Reset();
    songsDefault_.Reset();
}
