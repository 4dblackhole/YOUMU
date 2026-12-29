#include "SongFavoritesPanel.h"
#include "Presentation/SceneWheel.h"
#include "SongSelectLayout.h"
#include "SongSelectionText.h"
#include "Presentation/UiModal.h"
#include <shobjidl.h>
#include <wrl/client.h>
#include <algorithm>
#include <memory>
#include <utility>

using namespace PhantomCore;

using namespace song_select;
namespace
{
    constexpr std::size_t Rows = 6;
    void Text(Visual2DNode &node, std::wstring text) { RequireComponent<TextVisualComponent>(node).SetText(std::move(text)); }
    bool IsConfirmOrCancelKeyActive(const InputState &input)
    {
        if (input.IsKeyDown(VK_RETURN) || input.IsKeyDown(VK_ESCAPE)) return true;
        return input.WasKeyPressed(VK_RETURN) || input.WasKeyPressed(VK_ESCAPE);
    }
    // The Windows open/save dialog for one collection file (*.json): the chosen file, nothing when the player
    // cancelled, or why the dialog failed.
    std::variant<std::optional<std::filesystem::path>, std::string> ShowCollectionFileDialog(const bool save, const std::wstring &suggestedName,
                                                                  const std::wstring &title, const std::wstring &fileType)
    {
        const auto apartment = ComApartment::TryEnter(COINIT_APARTMENTTHREADED);
        Microsoft::WRL::ComPtr<IFileDialog> dialog;
        HRESULT result = save ? CoCreateInstance(__uuidof(FileSaveDialog), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))
                              : CoCreateInstance(__uuidof(FileOpenDialog), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));
        const COMDLG_FILTERSPEC types[]{{fileType.c_str(), L"*.json"}};
        const FILEOPENDIALOGOPTIONS options =
            FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | (save ? FOS_OVERWRITEPROMPT : FOS_FILEMUSTEXIST);
        if (SUCCEEDED(result)) result = dialog->SetOptions(options);
        if (SUCCEEDED(result)) result = dialog->SetFileTypes(1, types);
        if (SUCCEEDED(result)) result = dialog->SetDefaultExtension(L"json");
        if (SUCCEEDED(result)) result = dialog->SetTitle(title.c_str());
        if (SUCCEEDED(result) && save) result = dialog->SetFileName(suggestedName.c_str());
        if (SUCCEEDED(result)) result = dialog->Show(GetActiveWindow());
        if (result == HRESULT_FROM_WIN32(ERROR_CANCELLED)) return std::nullopt;
        Microsoft::WRL::ComPtr<IShellItem> item;
        if (SUCCEEDED(result)) result = dialog->GetResult(&item);
        PWSTR raw{};
        if (SUCCEEDED(result)) result = item->GetDisplayName(SIGDN_FILESYSPATH, &raw);
        const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> path(raw, &CoTaskMemFree);
        if (FAILED(result) || !path) return std::string("The collection file dialog failed.");
        return std::filesystem::path(path.get());
    }
}
Visual2DNode &SongFavoritesPanel::Button(Visual2DNode &parent, std::string name)
{
    auto &node = CreateButton(parent, {}, L"", std::move(name));
    ApplyButtonStyle(node, PaleBlue, FocusBlue, DeepBlue);
    auto &text = RequireComponent<TextVisualComponent>(node);
    text.SetFontSize(16);
    texts_->ApplyFont(text);
    return node;
}
void SongFavoritesPanel::Initialize(Visual2DCanvas &canvas, const TextCatalog &texts, const SkinSetSelection &skin,
                                    const UiTheme &theme, ScreenVisual2DManager *visuals)
{
    nameDialog_.emplace(canvas, skin, theme, "Favorites.Name", visuals);
    canvas_ = canvas;
    texts_ = texts;
    // The engine dialog frame: a shade over the screen that takes every press missing the panel, and the
    // centred panel, above the song list and below lists and hints opened from it.
    modal_.emplace(canvas, theme.Dialog(), "Favorites");
    overlay_ = modal_->Scrim();
    panel_ = modal_->Panel();
    ApplySpriteStyle(*panel_, PanelWhite, PanelWhite);
    const auto label = [this](const char *name, float size)
    {
        auto &node = CreateLabel(*panel_, {}, L"", name);
        auto &text = RequireComponent<TextVisualComponent>(node);
        text.SetFontSize(size);
        text.SetTextColor(DeepBlue);
        texts_->ApplyFont(text);
        return &node;
    };
    title_ = Borrowed<Visual2DNode>(label("Favorites.Title", 24));
    pattern_ = Borrowed<Visual2DNode>(label("Favorites.Pattern", 16));
    status_ = Borrowed<Visual2DNode>(label("Favorites.Status", 14));
    list_ = panel_->CreateChild("Favorites.Folders");
    create_ = Button(*panel_, "Favorites.Create");
    import_ = Button(*panel_, "Favorites.Import");
    export_ = Button(*panel_, "Favorites.Export");
    rename_ = Button(*panel_, "Favorites.Rename");
    remove_ = Button(*panel_, "Favorites.Delete");
    apply_ = Button(*panel_, "Favorites.Apply");
    close_ = Button(*panel_, "Favorites.Close");
    modal_->SetKeyButtons(apply_->Id(), close_->Id());
    previous_ = Button(*panel_, "Favorites.Previous");
    next_ = Button(*panel_, "Favorites.Next");
    Text(*previous_, L"↑");
    Text(*next_, L"↓");
    ApplyButtonStyle(*apply_, AccentBlue, AccentHover, PureWhite);
    modal_->Close();
    RefreshTexts();
    Layout();
}
void SongFavoritesPanel::Open(const SongFavorites &favorites, std::optional<std::string> chartHash,
                              SongCollectionChart label, std::wstring name,
                              const std::map<std::string, SongCollectionChart> &known)
{
    draft_ = favorites.Values();
    for (auto &folder : draft_.folders)
        for (auto &[hash, kept] : folder.charts)
        {
            const auto found = known.find(hash);
            if (kept == SongCollectionChart{} && found != known.end()) kept = found->second;
        }
    chartHash_ = std::move(chartHash);
    label_ = std::move(label);
    patternName_ = std::move(name);
    notice_.reset();
    error_ = favorites.LoadWarning().value_or(std::string{});
    SelectFirst();
    first_ = 0;
    applied_.reset();
    waitRelease_ = discardKeys_ = false;
    modal_->Open();
    RefreshTexts();
    Layout();
}
void SongFavoritesPanel::Close() noexcept
{
    if (nameDialog_) nameDialog_->Close();
    if (modal_) modal_->Close();
    ++revision_;
    applied_.reset();
}
void SongFavoritesPanel::Shutdown() noexcept
{
    Close();
    nameDialog_.reset();
    // The node borrows end before the dialog destroys the nodes.
    overlay_.Reset();
    panel_.Reset();
    title_.Reset();
    pattern_.Reset();
    list_.Reset();
    status_.Reset();
    create_.Reset();
    rename_.Reset();
    remove_.Reset();
    apply_.Reset();
    close_.Reset();
    previous_.Reset();
    next_.Reset();
    import_.Reset();
    export_.Reset();
    modal_.reset();
    canvas_.Reset();
    texts_.Reset();
    rowIds_.clear();
    memberIds_.clear();
}
void SongFavoritesPanel::SetViewport()
{
    if (panel_.Get()) Layout();
    if (nameDialog_) nameDialog_->Layout();
}
void SongFavoritesPanel::Layout()
{
    // The engine frame scales the panel down where it does not fit.
    constexpr float width = 600, height = 452;
    modal_->SetPanelSize({width, height});
    title_->SetBounds({24, 400, width - 150, 30});
    close_->SetBounds({width - 104, 400, 80, 30});
    pattern_->SetBounds({24, 352, width - 48, 36});
    pattern_->SetClipRect({0, 0, width - 48, 36});
    list_->SetBounds({24, 132, width - 88, 210});
    previous_->SetBounds({width - 54, 307, 30, 32});
    next_->SetBounds({width - 54, 132, 30, 32});
    const float third = (width - 64) / 3;
    create_->SetBounds({24, 90, third, 32});
    rename_->SetBounds({32 + third, 90, third, 32});
    remove_->SetBounds({40 + third * 2, 90, third, 32});
    status_->SetBounds({24, 53, width - 48, 32});
    apply_->SetBounds({width - 144, 12, 120, 32});
    // Import and export share the bottom row with Apply.
    const float file = std::clamp((width - 184) / 2, 1.0F, 120.0F);
    import_->SetBounds({24, 12, file, 32});
    export_->SetBounds({32 + file, 12, file, 32});
    RefreshRows();
}
void SongFavoritesPanel::RefreshTexts()
{
    if (!panel_) return;
    for (const auto &[node, key] : std::vector<std::pair<Visual2DNode *, const char *>>{
        {title_.Get(), "Favorites.title"}, {create_.Get(), "Favorites.create"}, {rename_.Get(), "Favorites.rename"},
        {remove_.Get(), "Favorites.remove"}, {apply_.Get(), "Favorites.apply"}, {close_.Get(), "Favorites.close"},
        {import_.Get(), "Favorites.import"}, {export_.Get(), "Favorites.export"}})
    {
        Text(*node, std::wstring{texts_->Get(key)});
        texts_->ApplyFont(RequireComponent<TextVisualComponent>(*node));
    }
    Text(*pattern_, !chartHash_ ? std::wstring{texts_->Get("Favorites.noPattern")} :
        std::wstring{texts_->Get("Favorites.pattern")} + patternName_);
    // An error wins over the last import/export notice, which wins over the hint.
    std::wstring status = notice_.value_or(std::wstring{texts_->Get("Favorites.hint")});
    if (!error_.empty()) status = std::wstring{texts_->Get("Favorites.error")} + DecodeDisplayText(error_);
    Text(*status_, std::move(status));
    for (auto *node : {pattern_.Get(), status_.Get()}) texts_->ApplyFont(RequireComponent<TextVisualComponent>(*node));
    RequireComponent<TextVisualComponent>(*status_).SetTextColor(error_.empty() ? MutedBlue : ui_colors::Error);
    RefreshRows();
}
void SongFavoritesPanel::RefreshRows()
{
    ++revision_;
    std::vector<NodeId> children;
    for (const auto &child : list_->Children()) children.push_back(child->Id());
    for (const auto id : children) static_cast<void>(list_->RemoveChild(id));
    rowIds_.clear();
    memberIds_.clear();
    first_ = std::min(first_, draft_.folders.size() > Rows ? draft_.folders.size() - Rows : 0);
    const float width = list_->NodeSize().width;
    for (std::size_t row = 0; row < Rows && first_ + row < draft_.folders.size(); ++row)
    {
        const auto &folder = draft_.folders[first_ + row];
        const float y = 175 - static_cast<float>(row) * 35;
        auto &member = Button(*list_, "Favorites.Member." + std::to_string(folder.id));
        member.SetBounds({0, y, 30, 30});
        member.SetEnabled(chartHash_.has_value());
        const bool checked = chartHash_ && folder.charts.contains(*chartHash_);
        Text(member, checked ? L"✓" : L"");
        ApplyButtonStyle(member, checked ? AccentBlue : PaleBlue, FocusBlue, checked ? PureWhite : DeepBlue);
        auto &name = Button(*list_, "Favorites.Folder." + std::to_string(folder.id));
        name.SetBounds({38, y, std::max(width - 38, 1.0F), 30});
        name.SetClipRect({0, 0, name.NodeSize().width, 30});
        auto &label = RequireComponent<TextVisualComponent>(name);
        label.SetHorizontalAlignment(TextAlignment::Leading);
        label.SetContentBounds({6, 0, std::max(width - 50, 1.0F), 30});
        Text(name, folder.name);
        ApplyButtonStyle(name, selected_ == folder.id ? FocusBlue : PureWhite, PaleBlue, DeepBlue);
        rowIds_.push_back({name.Id(), folder.id});
        memberIds_.push_back({member.Id(), folder.id});
    }
    if (draft_.folders.empty())
    {
        auto &empty = CreateLabel(*list_, {0, 60, width, 70}, std::wstring{texts_->Get("Favorites.empty")}, "Favorites.Empty");
        auto &text = RequireComponent<TextVisualComponent>(empty);
        text.SetTextColor(MutedBlue);
        text.SetFontSize(16);
        texts_->ApplyFont(text);
    }
    const bool chosen = Selected() != nullptr;
    rename_->SetEnabled(chosen);
    remove_->SetEnabled(chosen);
    export_->SetEnabled(chosen);
    previous_->SetEnabled(first_ > 0);
    next_->SetEnabled(first_ + Rows < draft_.folders.size());
}
void SongFavoritesPanel::MoveList(int delta)
{
    const auto maximum = draft_.folders.size() > Rows ? draft_.folders.size() - Rows : 0;
    first_ = static_cast<std::size_t>(std::clamp<std::ptrdiff_t>(static_cast<std::ptrdiff_t>(first_) + delta, 0, static_cast<std::ptrdiff_t>(maximum)));
    RefreshRows();
}
void SongFavoritesPanel::EditName(bool create)
{
    const auto *folder = Selected();
    if (!create && !folder) return;
    creating_ = create;
    nameDialog_->Open({std::wstring{texts_->Get(create ? "Favorites.create" : "Favorites.rename")},
                       std::wstring{texts_->Get("Favorites.name")}, std::wstring{texts_->Get("Favorites.ok")},
                       std::wstring{texts_->Get("Favorites.cancel")}, create ? L"" : folder->name,
                       std::wstring{texts_->Get("Favorites.nameTooLong")}});
}
void SongFavoritesPanel::TakeName(std::wstring name)
{
    // The name dialog handed the name on: it stays open with the reason until a name passes.
    auto checked = SongFavoritesValues::CheckFolderName(name);
    if (auto *problem = std::get_if<std::string>(&checked))
    {
        nameDialog_->Refuse(DecodeDisplayText(*problem));
        return;
    }
    name = std::move(std::get<std::wstring>(checked));
    if (auto problem = draft_.NameProblem(name, creating_ ? std::nullopt : selected_))
    {
        nameDialog_->Refuse(DecodeDisplayText(*problem));
        return;
    }
    nameDialog_->Close();
    ApplyName(std::move(name));
}
void SongFavoritesPanel::ApplyName(std::wstring name)
{
    // The dialog checked the name; a problem here is still shown rather than lost.
    if (creating_)
    {
        auto created = draft_.Create(std::move(name));
        if (auto *problem = std::get_if<std::string>(&created)) { ShowError(std::move(*problem)); return; }
        selected_ = std::get<std::uint64_t>(created);
        first_ = draft_.folders.size() > Rows ? draft_.folders.size() - Rows : 0;
    }
    else if (selected_)
    {
        if (auto problem = draft_.Rename(*selected_, std::move(name)))
        {
            ShowError(std::move(*problem));
            return;
        }
    }
    RefreshRows();
}
std::optional<NodeId> SongFavoritesPanel::TakeFocusRequest() noexcept
{
    return nameDialog_ ? nameDialog_->TakeFocusRequest() : std::nullopt;
}
const SongFavoriteFolder *SongFavoritesPanel::Selected() const noexcept
{
    return selected_ ? draft_.Find(*selected_) : nullptr;
}
void SongFavoritesPanel::SelectFirst() noexcept
{
    selected_.reset();
    if (!draft_.folders.empty()) selected_ = draft_.folders.front().id;
}
void SongFavoritesPanel::ShowSelected()
{
    if (!selected_) return;
    const auto found = std::ranges::find(draft_.folders, *selected_, &SongFavoriteFolder::id);
    const auto index = static_cast<std::size_t>(found - draft_.folders.begin());
    if (index < first_) first_ = index;
    else if (index >= first_ + Rows) first_ = index + 1 - Rows;
}
std::optional<std::filesystem::path> SongFavoritesPanel::PickFile(const bool save, const std::wstring &suggestedName)
{
    if (picker_)
    {
        auto chosen = picker_(save, suggestedName);
        discardKeys_ = waitRelease_ = true;
        return chosen;
    }
    const auto title = std::wstring{texts_->Get(save ? "Favorites.export" : "Favorites.import")};
    auto shown = ShowCollectionFileDialog(save, suggestedName, title, std::wstring{texts_->Get("Favorites.fileType")});
    if (auto *problem = std::get_if<std::string>(&shown))
    {
        ShowError(std::move(*problem));
        return std::nullopt;
    }
    discardKeys_ = waitRelease_ = true;
    return std::get<std::optional<std::filesystem::path>>(std::move(shown));
}
void SongFavoritesPanel::ImportCollection()
{
    const auto path = PickFile(false, L"");
    if (!path) return;
    auto read = SongFavorites::ReadCollectionFile(*path);
    if (auto *problem = std::get_if<std::string>(&read))
    {
        // A damaged file or one that cannot be opened.
        ShowError(std::move(*problem));
        return;
    }
    auto &collection = std::get<SongFavoriteFolder>(read);
    // A collection with the same name takes the file's charts; otherwise the file adds a collection.
    const bool merged = draft_.FindName(collection.name) != nullptr;
    const auto name = collection.name;
    const auto count = collection.charts.size();
    auto joined = draft_.Merge(std::move(collection));
    if (auto *problem = std::get_if<std::string>(&joined))
    {
        ShowError(std::move(*problem));
        return;
    }
    selected_ = std::get<std::uint64_t>(joined);
    ShowSelected();
    error_.clear();
    notice_ = std::wstring{texts_->Get(merged ? "Favorites.merged" : "Favorites.imported")} + name + L" (" +
              std::to_wstring(count) + L")";
    RefreshTexts();
}
void SongFavoritesPanel::ExportCollection()
{
    const auto *folder = Selected();
    if (!folder) return;
    const auto path = PickFile(true, SongFavorites::CollectionFileStem(folder->name) + L".json");
    if (!path) return;
    if (auto problem = SongFavorites::WriteCollectionFile(*path, *folder))
    {
        ShowError(std::move(*problem));
        return;
    }
    error_.clear();
    notice_ = std::wstring{texts_->Get("Favorites.exported")} + path->filename().wstring();
    RefreshTexts();
}
bool SongFavoritesPanel::ProcessAction(const Action &action)
{
    if (!IsVisible()) return false;
    // The name dialog sits above the panel and answers its own actions first.
    if (nameDialog_ && nameDialog_->IsOpen())
    {
        auto answer = nameDialog_->ProcessAction(action);
        if (answer.name) TakeName(std::move(*answer.name));
        return answer.handled;
    }
    if (action.Type() != ActionType::Clicked) return false;
    if (action.source == close_->Id()) { Close(); return true; }
    if (action.source == apply_->Id()) { applied_ = draft_; return true; }
    if (action.source == create_->Id()) { EditName(true); return true; }
    if (action.source == import_->Id()) { ImportCollection(); return true; }
    if (action.source == export_->Id()) { ExportCollection(); return true; }
    if (action.source == rename_->Id()) { EditName(false); return true; }
    if (action.source == remove_->Id())
    {
        if (selected_) draft_.Remove(*selected_);
        SelectFirst();
        RefreshRows();
        return true;
    }
    if (action.source == previous_->Id()) { MoveList(-1); return true; }
    if (action.source == next_->Id()) { MoveList(1); return true; }
    // The whole name row is the check box's hit area too: it selects the folder and puts the chart in or out.
    for (const auto &[node, id] : rowIds_) if (action.source == node)
    {
        selected_ = id;
        ToggleMember(id);
        return true;
    }
    for (const auto &[node, id] : memberIds_) if (action.source == node)
    {
        ToggleMember(id);
        return true;
    }
    return false;
}
void SongFavoritesPanel::ToggleMember(const std::uint64_t id)
{
    // Without a selected chart the check boxes wait; the row still selects its folder.
    const auto *folder = chartHash_ ? draft_.Find(id) : nullptr;
    const auto problem = folder ? draft_.SetMembership(id, *chartHash_, !folder->charts.contains(*chartHash_), label_)
                                : std::nullopt;
    if (problem)
    {
        ShowError(*problem);
        return;
    }
    RefreshRows();
}
void SongFavoritesPanel::ProcessInput(const InputState &input, const KeyboardResult &keys,
                                      const std::optional<Point> pointer)
{
    if (!IsVisible()) return;
    // While the name dialog is open its field, buttons and Enter/Esc answer; the panel behind waits.
    if (nameDialog_ && nameDialog_->IsOpen())
    {
        auto answer = nameDialog_->ProcessInput(input, keys);
        if (answer.name) TakeName(std::move(*answer.name));
        return;
    }
    if (pointer && list_->BoundsInCanvas().Contains(*pointer) && SceneWheelDelta(input) != 0)
        MoveList(SceneWheelDelta(input) > 0 ? -1 : 1);
    if (discardKeys_) { discardKeys_ = false; return; }
    if (waitRelease_)
    {
        if (!IsConfirmOrCancelKeyActive(input))
            waitRelease_ = false;
        return;
    }
    // Esc and Enter are the Close and Apply buttons' clicks.
    if (const auto key = modal_->KeyChoice(input, keys))
        static_cast<void>(ProcessAction(Action{*key, Action::Clicked{}, 0}));
}
std::optional<SongFavoritesValues> SongFavoritesPanel::TakeApplied() { return std::exchange(applied_, std::nullopt); }
void SongFavoritesPanel::ShowError(std::string error) { error_ = std::move(error); RefreshTexts(); }
