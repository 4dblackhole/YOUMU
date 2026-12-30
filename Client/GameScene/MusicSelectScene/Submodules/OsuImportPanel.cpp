#include "OsuImportPanel.h"
#include "Presentation/SceneWheel.h"
#include "SongSelectLayout.h"
#include "SongSelectionText.h"
#include "Presentation/UiFonts.h"
#include <algorithm>
#include <utility>

using namespace PhantomCore;

using namespace song_select;
namespace
{
    constexpr std::size_t Rows = 7;
    constexpr float RowPitch = 35, RowHeight = 30;
    // The progress state: the panel height and the bar of the loading screen (6px, filled from the left).
    constexpr float ProgressHeight = 196, ProgressBarHeight = 6;
    void Text(Visual2DNode &node, std::wstring text) { RequireComponent<TextVisualComponent>(node).SetText(std::move(text)); }
    bool IsConfirmOrCancelKeyActive(const InputState &input)
    {
        if (input.IsKeyDown(VK_RETURN) || input.IsKeyDown(VK_ESCAPE)) return true;
        return input.WasKeyPressed(VK_RETURN) || input.WasKeyPressed(VK_ESCAPE);
    }
}
Visual2DNode &OsuImportPanel::Button(Visual2DNode &parent, std::string name)
{
    auto &node = CreateButton(parent, {}, L"", std::move(name));
    ApplyButtonStyle(node, PaleBlue, FocusBlue, DeepBlue);
    auto &text = RequireComponent<TextVisualComponent>(node);
    text.SetFontSize(16);
    texts_->ApplyFont(text);
    return node;
}
void OsuImportPanel::Initialize(Visual2DCanvas &canvas, const TextCatalog &texts)
{
    canvas_ = canvas;
    texts_ = texts;
    // The engine dialog frame: a shade over the screen that takes every press missing the panel, and the
    // centred panel, above the song list and below lists and hints opened from it.
    modal_.emplace(canvas, theme_->Dialog(), "OsuImport");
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
    title_ = Borrowed<Visual2DNode>(label("OsuImport.Title", 24));
    folder_ = Borrowed<Visual2DNode>(label("OsuImport.Folder", 16));
    status_ = Borrowed<Visual2DNode>(label("OsuImport.Status", 14));
    list_ = panel_->CreateChild("OsuImport.Difficulties");
    import_ = Button(*panel_, "OsuImport.Import");
    cancel_ = Button(*panel_, "OsuImport.Cancel");
    modal_->SetKeyButtons(import_->Id(), cancel_->Id());
    previous_ = Button(*panel_, "OsuImport.Previous");
    next_ = Button(*panel_, "OsuImport.Next");
    Text(*previous_, L"↑");
    Text(*next_, L"↓");
    ApplyButtonStyle(*import_, AccentBlue, AccentHover, PureWhite);
    barTrack_ = CreatePanel(*panel_, {}, "OsuImport.ProgressTrack");
    ApplyFlatStyle(*barTrack_, PaleBlue);
    barFill_ = CreatePanel(*barTrack_, {}, "OsuImport.ProgressFill");
    ApplyFlatStyle(*barFill_, AccentBlue);
    count_ = Borrowed<Visual2DNode>(label("OsuImport.ProgressCount", 17));
    // The count uses the number face, italic extra bold like the other counts of the game.
    const auto countFace = fonts_->Number(800);
    auto &countText = RequireComponent<TextVisualComponent>(*count_);
    countText.SetFont(countFace.font);
    countText.SetFontWeight(countFace.weight);
    modal_->Close();
    RefreshTexts();
    Layout();
}
void OsuImportPanel::ShowProgress(const std::wstring &folder, const OsuImportProgress &progress)
{
    if (!modal_)
        return;
    const bool opening = !ShowsProgress();
    if (!opening)
    {
        const bool sameCount = progress.done == progress_->done && progress.total == progress_->total;
        const bool sameText = folder == folderName_ && progress.current == progress_->current;
        if (sameCount && sameText)
            return;
    }
    folderName_ = folder;
    progress_ = progress;
    if (opening)
    {
        cancelRequested_ = false;
        // The Enter or click that started the step must not cancel it.
        waitRelease_ = true;
        modal_->Open();
    }
    RefreshTexts();
    Layout();
}
void OsuImportPanel::HideProgress() noexcept
{
    if (!progress_)
        return;
    progress_.reset();
    cancelRequested_ = false;
    if (modal_)
        modal_->Close();
    ++revision_;
}
void OsuImportPanel::Open(std::wstring folder, std::vector<OsuImportDifficulty> difficulties)
{
    progress_.reset();
    folderName_ = std::move(folder);
    difficulties_ = std::move(difficulties);
    checked_.assign(difficulties_.size(), false);
    for (std::size_t index = 0; index < difficulties_.size(); ++index)
        checked_[index] = difficulties_[index].IsReady();
    selected_.reset();
    first_ = 0;
    choice_.reset();
    // The Enter or click that opened the folder dialog must not answer this list.
    waitRelease_ = true;
    modal_->Open();
    RefreshTexts();
    Layout();
}
void OsuImportPanel::Close() noexcept
{
    if (!IsVisible()) return;
    modal_->Close();
    ++revision_;
    // Hiding the progress is no answer: the step keeps running and shows again with the screen.
    if (progress_) return;
    if (!choice_) choice_ = OsuImportCancelled{};
}
void OsuImportPanel::Shutdown() noexcept
{
    if (modal_) modal_->Close();
    // The node borrows end before the dialog destroys the nodes.
    overlay_.Reset();
    panel_.Reset();
    title_.Reset();
    folder_.Reset();
    list_.Reset();
    status_.Reset();
    import_.Reset();
    cancel_.Reset();
    previous_.Reset();
    next_.Reset();
    barTrack_.Reset();
    barFill_.Reset();
    count_.Reset();
    modal_.reset();
    progress_.reset();
    canvas_.Reset();
    texts_.Reset();
    rowIds_.clear();
    checkIds_.clear();
}
void OsuImportPanel::SetViewport() { if (panel_.Get()) Layout(); }
void OsuImportPanel::Layout()
{
    // The engine frame scales the panel down where it does not fit.
    constexpr float width = 640, progressWidth = 480;
    ++revision_;
    ShowListParts(!progress_);
    if (progress_)
    {
        LayoutProgress(progressWidth);
        return;
    }
    constexpr float height = 452;
    modal_->SetPanelSize({width, height});
    title_->SetBounds({24, 400, width - 48, 30});
    folder_->SetBounds({24, 364, width - 48, 26});
    folder_->SetClipRect({0, 0, width - 48, 26});
    list_->SetBounds({24, 108, width - 88, 245});
    previous_->SetBounds({width - 54, 321, 30, 32});
    next_->SetBounds({width - 54, 108, 30, 32});
    status_->SetBounds({24, 56, width - 48, 44});
    status_->SetClipRect({0, 0, width - 48, 44});
    cancel_->SetBounds({width - 240, 12, 88, 32});
    import_->SetBounds({width - 144, 12, 120, 32});
    RefreshRows();
}
void OsuImportPanel::ShowListParts(const bool shown)
{
    for (auto *node : {list_.Get(), import_.Get(), previous_.Get(), next_.Get()})
        node->SetVisible(shown);
    for (auto *node : {barTrack_.Get(), count_.Get()})
        node->SetVisible(!shown);
}
void OsuImportPanel::LayoutProgress(const float width)
{
    modal_->SetPanelSize({width, ProgressHeight});
    title_->SetBounds({24, 146, width - 48, 30});
    folder_->SetBounds({24, 116, width - 48, 24});
    folder_->SetClipRect({0, 0, width - 48, 24});
    const float barWidth = width - 48;
    barTrack_->SetBounds({24, 96, barWidth, ProgressBarHeight});
    const float shown = progress_->total == 0
        ? 0.0F
        : static_cast<float>(std::min(progress_->done, progress_->total)) / static_cast<float>(progress_->total);
    barFill_->SetBounds({0, 0, barWidth * shown, ProgressBarHeight});
    count_->SetBounds({24, 60, 72, 26});
    status_->SetBounds({96, 60, width - 120, 26});
    status_->SetClipRect({0, 0, width - 120, 26});
    cancel_->SetBounds({width - 112, 12, 88, 32});
}
void OsuImportPanel::RefreshTexts()
{
    if (!panel_) return;
    ++revision_;
    for (const auto &[node, key] : std::vector<std::pair<Visual2DNode *, const char *>>{
        {title_.Get(), progress_ ? "OsuImport.convertTitle" : "OsuImport.title"}, {import_.Get(), "OsuImport.import"},
        {cancel_.Get(), "OsuImport.cancel"}})
    {
        Text(*node, std::wstring{texts_->Get(key)});
        texts_->ApplyFont(RequireComponent<TextVisualComponent>(*node));
    }
    Text(*folder_, folderName_);
    for (auto *node : {folder_.Get(), status_.Get()}) texts_->ApplyFont(RequireComponent<TextVisualComponent>(*node));
    if (progress_)
    {
        Text(*count_, std::to_wstring(progress_->done) + L" / " + std::to_wstring(progress_->total));
        Text(*status_, progress_->current);
        texts_->ApplyFont(RequireComponent<TextVisualComponent>(*status_));
        RequireComponent<TextVisualComponent>(*status_).SetTextColor(MutedBlue);
        return;
    }
    RefreshRows();
}
std::wstring OsuImportPanel::RowText(const OsuImportDifficulty &difficulty) const
{
    // A difficulty that was never converted, or a chart without a name, shows its file name instead.
    const auto &chart = difficulty.chart;
    const bool named = chart && !chart->name.empty();
    auto text = named ? DecodeDisplayText(chart->Label()) : difficulty.source.filename().native();
    if (chart && !chart->maker.empty())
        text += L"  ·  " + DecodeDisplayText(chart->maker);
    if (difficulty.IsAlreadyImported()) text += L"  —  " + std::wstring{texts_->Get("OsuImport.exists")};
    if (difficulty.Problem() != nullptr) text += L"  —  " + std::wstring{texts_->Get("OsuImport.failed")};
    return text;
}
void OsuImportPanel::RefreshRows()
{
    ++revision_;
    std::vector<NodeId> children;
    for (const auto &child : list_->Children()) children.push_back(child->Id());
    for (const auto id : children) static_cast<void>(list_->RemoveChild(id));
    rowIds_.clear();
    checkIds_.clear();
    first_ = std::min(first_, difficulties_.size() > Rows ? difficulties_.size() - Rows : 0);
    const float width = list_->NodeSize().width;
    for (std::size_t row = 0; row < Rows && first_ + row < difficulties_.size(); ++row)
    {
        const std::size_t index = first_ + row;
        const auto &difficulty = difficulties_[index];
        const bool ready = difficulty.IsReady();
        const float y = static_cast<float>(Rows - 1 - row) * RowPitch;
        auto &check = Button(*list_, "OsuImport.Check." + std::to_string(index));
        check.SetBounds({0, y, 30, RowHeight});
        check.SetEnabled(ready);
        Text(check, checked_[index] ? L"✓" : L"");
        ApplyButtonStyle(check, checked_[index] ? AccentBlue : PaleBlue, FocusBlue, checked_[index] ? PureWhite : DeepBlue);
        auto &name = Button(*list_, "OsuImport.Difficulty." + std::to_string(index));
        name.SetBounds({38, y, std::max(width - 38, 1.0F), RowHeight});
        name.SetClipRect({0, 0, name.NodeSize().width, RowHeight});
        auto &label = RequireComponent<TextVisualComponent>(name);
        label.SetHorizontalAlignment(TextAlignment::Leading);
        label.SetContentBounds({6, 0, std::max(width - 50, 1.0F), RowHeight});
        Text(name, RowText(difficulty));
        ApplyButtonStyle(name, selected_ == index ? FocusBlue : PureWhite, PaleBlue, ready ? DeepBlue : MutedBlue);
        rowIds_.push_back({name.Id(), index});
        checkIds_.push_back({check.Id(), index});
    }
    previous_->SetEnabled(first_ > 0);
    next_->SetEnabled(first_ + Rows < difficulties_.size());
    import_->SetEnabled(std::ranges::find(checked_, true) != checked_.end());
    RefreshStatus();
}
void OsuImportPanel::RefreshStatus()
{
    // The selected row explains itself; otherwise the line says what the buttons do.
    const auto *const problem = selected_ ? difficulties_[*selected_].Problem() : nullptr;
    const bool anyReady = std::ranges::any_of(difficulties_, [](const auto &entry) { return entry.IsReady(); });
    std::wstring text{texts_->Get(anyReady ? "OsuImport.hint" : "OsuImport.none")};
    if (problem) text = DecodeDisplayText(*problem);
    Text(*status_, std::move(text));
    RequireComponent<TextVisualComponent>(*status_).SetTextColor(problem ? ui_colors::Error : MutedBlue);
}
void OsuImportPanel::MoveList(int delta)
{
    const auto maximum = difficulties_.size() > Rows ? difficulties_.size() - Rows : 0;
    first_ = static_cast<std::size_t>(std::clamp<std::ptrdiff_t>(static_cast<std::ptrdiff_t>(first_) + delta, 0, static_cast<std::ptrdiff_t>(maximum)));
    RefreshRows();
}
void OsuImportPanel::AnswerImport()
{
    OsuImportChosen chosen;
    for (std::size_t index = 0; index < checked_.size(); ++index)
        if (checked_[index]) chosen.indices.push_back(index);
    // Import without a checked difficulty is not an answer; the button is disabled for it.
    if (!chosen.indices.empty()) Finish(std::move(chosen));
}
void OsuImportPanel::AnswerCancel()
{
    Finish(OsuImportCancelled{});
}
void OsuImportPanel::Finish(OsuImportChoice choice)
{
    choice_ = std::move(choice);
    modal_->Close();
    ++revision_;
}
bool OsuImportPanel::ProcessAction(const Action &action)
{
    if (!IsVisible() || action.Type() != ActionType::Clicked) return false;
    if (progress_)
    {
        if (action.source == cancel_->Id()) cancelRequested_ = true;
        return true;
    }
    if (action.source == cancel_->Id()) { AnswerCancel(); return true; }
    if (action.source == import_->Id()) { AnswerImport(); return true; }
    if (action.source == previous_->Id()) { MoveList(-1); return true; }
    if (action.source == next_->Id()) { MoveList(1); return true; }
    // The whole name row is the check box's hit area too: it selects the row (its status line) and checks it.
    for (const auto &[node, index] : rowIds_) if (action.source == node)
    {
        selected_ = index;
        ToggleChecked(index);
        return true;
    }
    for (const auto &[node, index] : checkIds_) if (action.source == node)
    {
        ToggleChecked(index);
        return true;
    }
    return false;
}
void OsuImportPanel::ToggleChecked(const std::size_t index)
{
    if (difficulties_[index].IsReady()) checked_[index] = !checked_[index];
    RefreshRows();
}
void OsuImportPanel::ProcessInput(const InputState &input, std::optional<Point> pointer)
{
    if (!IsVisible()) return;
    const bool wheelOnList = !progress_ && pointer && list_->BoundsInCanvas().Contains(*pointer);
    if (wheelOnList && SceneWheelDelta(input) != 0)
        MoveList(SceneWheelDelta(input) > 0 ? -1 : 1);
    if (waitRelease_)
    {
        if (!IsConfirmOrCancelKeyActive(input))
            waitRelease_ = false;
        return;
    }
    // Esc and Enter are the Cancel and Import buttons' clicks (Cancel stops the conversion while it runs). The panel
    // holds no field and no field outside it keeps the focus while it is open: no key is a field's.
    if (const auto key = modal_->KeyChoice(input, KeyboardResult{}))
        static_cast<void>(ProcessAction(Action{*key, Action::Clicked{}, 0}));
}
std::optional<OsuImportChoice> OsuImportPanel::TakeChoice() { return std::exchange(choice_, std::nullopt); }
