#include "EditorModeTests.h"
#include "QuietTextHost.h"
#include "DrawPacketQueries.h"
#include "CanvasQueries.h"
#include "EditorTestScreen.h"
#include "Catalog/ChartHash.h"
#include "Editing/ChartEditor.h"
#include "EditorScene/Submodules/EditorPatternCreation.h"
#include "EditorScene/Submodules/EditorFindReplace.h"
#include "EditorScene/Submodules/Tabs/EditorComposeTab.h"
#include "EditorScene/Submodules/EditorTextFields.h"
#include "EditorScene/Submodules/EditorView.h"
#include "EditorScene/Submodules/EditorPreviewPlay.h"
#include "EditorScene/Submodules/Tabs/EditorPreviewPane.h"
#include "EditorScene/Submodules/Modes/EditorModeFactory.h"
#include "EditorScene/Submodules/Modes/Taiko/TaikoEditorMode.h"
#include "EditorScene/Submodules/Modes/Taiko/TaikoEditorNoteLook.h"
#include "EditorScene/Submodules/Modes/Taiko/TaikoEditorNoteInspector.h"
#include "Presentation/DisplayText.h"
#include "Presentation/ModePresentation.h"
#include "EditorScene/Submodules/Modes/Taiko/TaikoEditorPlacement.h"
#include "EditorScene/Submodules/Modes/Taiko/TaikoEditorTool.h"
#include "EditorScene/Submodules/Modes/Taiko/TaikoPlayableNotes.h"
#include "EditorScene/Submodules/Modes/Taiko/TaikoScoreViewport.h"
#include "EditorScene/Submodules/Modes/Taiko/TaikoEditorLayout.h"
#include "EditorScene/Submodules/ComposeAutomationTrack.h"
#include "EditorScene/Submodules/EditorCutMarks.h"
#include "EditorScene/Submodules/EditorChangeMarks.h"
#include "EditorScene/Submodules/EditorTimingKinds.h"
#include "GameFlow/GameplayLaunchStore.h"
#include "GameScene/MusicSelectScene/Submodules/EditorDocumentLoader.h"
#include "Parsing/ChartParser.h"
#include "Presentation/BackgroundLayout.h"
#include "ScopedTestFolder.h"
#include "Taiko/Submodules/TaikoChartNotes.h"
#include "Taiko/Submodules/TaikoSoundIds.h"
#include "TestAssets.h"
#include "Taiko/TaikoMode.h"
#include "Texts/EditorScene/Taiko/TaikoEditorTexts.h"
#include <memory>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <limits>
#include <iostream>
#include <map>
#include <ranges>
#include <span>
#include <stdexcept>
#include <thread>
#include <tuple>
#include <Windows.h>
#include "../ChartFixtures.h"
#include "../RecordStoreResults.h"
#include "Utf8/Utf8.h"

using namespace PhantomCore;

void TestEditorTextFieldFonts()
{
    const BuiltInAssets assets = InstallTestAssets();
    const UiFonts fonts{assets};
    const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
    const UiTheme &theme = *themeOwner;
    QuietTextHost host;
    Visual2DCanvas canvas;
    auto &parent = canvas.Root().CreateChild("Editor.Fields");
    EditorTextFields fields{theme};
    fields.Initialize(parent, &host);
    const auto accept = [](const EditorActionContext &, const std::string &) -> std::optional<EditorMessage>
    { return std::nullopt; };
    const auto declare = [&] {
        fields.Begin();
        fields.Declare("Base BPM", {0, 0, 120, 24}, L"120", accept, true);
        fields.Declare("Title", {0, 40, 240, 24}, L"Song", accept, false);
        fields.End();
    };
    declare();
    if (parent.Children().size() != 2)
        throw std::runtime_error("Each declared editor field gets one text field node.");
    const auto *number = parent.Children()[0]->GetComponent<TextFieldComponent>();
    const auto *title = parent.Children()[1]->GetComponent<TextFieldComponent>();
    if (!number || !title)
        throw std::runtime_error("Each field node has a text field.");
    if (number->Text() != L"120" || title->Text() != L"Song")
        throw std::runtime_error("A declared field shows the document's value.");
    if (number->Style().text.fonts.base != fonts.NumberMedium() || number->Style().text.size != 15)
        throw std::runtime_error("An editor number field uses the Barlow number face at 15.");
    const auto &choose = title->Style().text.fonts;
    if (choose.For(L"Song") != fonts.Latin() || choose.For(L"노래") != fonts.Cjk())
        throw std::runtime_error("An editor text field picks Nunito or Noto Sans KR by its text.");
    if (!number->Rules().allowedCharacters || number->Rules().allowedCharacters->find(U'a') != std::u32string::npos)
        throw std::runtime_error("An editor number field takes no letters.");
    declare();
    if (parent.Children().size() != 2)
        throw std::runtime_error("A field declared again reuses its node.");
    fields.Begin();
    fields.Declare("Title", {0, 40, 240, 24}, L"Song", accept, false);
    fields.End();
    if (parent.Children()[0]->IsVisible() || !parent.Children()[1]->IsVisible())
        throw std::runtime_error("A field not declared in a build is hidden.");
    fields.Shutdown();
    if (fields.Available())
        throw std::runtime_error("Shutdown forgets the host.");
    std::cout << "Editor fields: number face, text face choice, reuse by key and hiding passed." << std::endl;
}

namespace
{
    // A Korean and an English catalog, made by each test that draws with them.
    struct TestCatalogs
    {
        TextCatalog ko, en;
        explicit TestCatalogs(const BuiltInAssets &assets) : ko(assets), en(assets)
        {
            en.SetLanguage(Language::English);
        }
        [[nodiscard]] const TextCatalog &Get(Language language) const noexcept
        {
            return language == Language::Korean ? ko : en;
        }
    };
} // namespace
namespace
{
    // Default areas lent to a mode: the centre as the edit area, and the Taiko lane laid across it.
    // Score at 100% (cursor in the first row): bar lines from x 321 (the area's 288, the pad 12 and the lane's 21 past
    // the first bar line), measures 225.5 wide, the first lane band centred 43 under the area's top (34 high below a
    // 16-high number band, 10 below the top).
    constexpr auto Places = editor_layout::RealtimePlaces(editor_layout::BaseWidth, DefaultEditorSplitHeight);
    constexpr auto Lane = taiko_editor_layout::RealtimeLaneIn(Places.centre);
    constexpr float JudgeX = Lane.judgeX, ScoreLeft = 321, MeasureWidth = 225.5F;
    // The edit area (LaneTop, LaneHeight), the lane's band in it (NotesTop, NotesHeight), and the middle of the band's
    // notes and of the score's first row.
    constexpr float LaneTop = Places.centre.y, LaneHeight = Places.centre.height;
    constexpr float NotesTop = Lane.band.y, NotesHeight = Lane.band.height;
    constexpr float LaneY = Lane.centerY, ScoreY = editor_layout::BodyTop + 43;
    // Taiko tools whose note is hit twice (big Don 3, big Kat 4, purple 5): two expected-hit markers.
    [[nodiscard]] constexpr bool BigOrPurple(const int tool) noexcept
    {
        return tool >= 3 && tool <= 5;
    }
    // At spacing 1 a whole note at Base BPM spans 16 sixteenths of 85% of the lane's normal head.
    constexpr float NormalHead = taiko_editor_layout::RealtimeNoteDiameter, WholeNotePixels = NormalHead * 16 * .85F;

    // The editor's range queries fill a caller's buffer; the checks read a fresh one.
    std::vector<const CompiledPatternNote *> NotesInMeasures(const IEditorDocument &document, std::int64_t begin,
                                                             std::int64_t end)
    {
        std::vector<const CompiledPatternNote *> notes;
        document.NotesInMeasures(begin, end, notes);
        return notes;
    }

    void Check(bool value, const char *message)
    {
        if (!value)
            throw std::runtime_error(message);
    }
    // An edit the test expects the document or the workspace to take; a refusal fails the test with its reason.
    void Accept(std::optional<EditError> refused)
    {
        if (refused)
            throw std::runtime_error(refused->message);
    }
    void Accept(const std::optional<EditorMessage> &refused)
    {
        if (refused)
            throw std::runtime_error(std::string(refused->Describe()));
    }
    void Accept(const std::optional<EditorWorkspace::BlockRefusal> &refused)
    {
        if (!refused)
            return;
        const auto *error = std::get_if<EditorMessage>(&*refused);
        throw std::runtime_error(error ? std::string(error->Describe()) : "The mode refused a note of the block.");
    }
    void AcceptSave(const std::optional<EditorWorkspace::SaveRefusal> &refused)
    {
        if (refused)
            throw std::runtime_error("Save was refused.");
    }
    // A pattern search the test expects to run; a refusal fails the test with its reason.
    std::vector<PatternMatch> Found(std::variant<std::vector<PatternMatch>, EditorMessage> found)
    {
        if (const auto *refused = std::get_if<EditorMessage>(&found))
            throw std::runtime_error(std::string(refused->Describe()));
        return std::get<std::vector<PatternMatch>>(std::move(found));
    }
    class RecordingCanvas final : public IEditorModeDrawing
    {
      public:
        std::vector<Rect> rectangles;
        std::vector<Color> rectangleColors;
        // Only what Box drew (flat bodies and bars), apart from the images.
        std::vector<std::pair<Rect, Color>> boxes;
        std::vector<bool> selectedButtons;
        float deviceScale{1};
        EditorDisplayValues displayValues;
        EditorDisplayValues &DisplayValues() noexcept override { return displayValues; }
        float PixelScale() const noexcept override { return deviceScale; }
        // The note panel is open (an empty body: these checks look at what is drawn, not where).
        EditorModeAreas areas = [] {
            EditorModeAreas open;
            open.inspector = Rect{};
            return open;
        }();
        EditorModeAreas Areas() const noexcept override { return areas; }
        // The canvas's own selection, standing in for the one the game client lends the common view.
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        const SkinSetSelection &Skin() const noexcept override { return skin; }
        // Chart BGs drawn as a screen shows them, with their offset in the box's units.
        struct Covered
        {
            Rect box;
            Point offset;
        };
        std::vector<Covered> covered;
        void CoveredThumbnail(Rect r, const std::filesystem::path &, Point offset, Color) override
        {
            covered.push_back({r, offset});
        }
        std::vector<std::function<void()>> actions;
        // Where each action's press area is.
        std::vector<Rect> regions;
        std::vector<std::filesystem::path> images;
        std::vector<Rect> imageRectangles;
        // Turned skin parts (long notes across the lane), in drawing order.
        struct Turned
        {
            Rect rect;
            std::filesystem::path path;
            Color color;
            std::uint8_t turns{};
        };
        std::vector<Turned> turned;
        void TurnedImage(Rect r, const std::filesystem::path &path, Color color, std::uint8_t turns) override
        {
            turned.push_back({r, path, color, turns});
        }
        // A PNG's size from its header, read once per path as the surface reads the picture's once per redraw.
        std::map<std::filesystem::path, std::optional<Size>> sizes;
        std::optional<Size> SkinImageSize(const std::filesystem::path &path) override
        {
            if (const auto known = sizes.find(path); known != sizes.end())
                return known->second;
            return sizes[path] = ReadSize(path);
        }
        static std::optional<Size> ReadSize(const std::filesystem::path &path)
        {
            std::ifstream file(path, std::ios::binary);
            std::array<unsigned char, 24> header{};
            if (!file.read(reinterpret_cast<char *>(header.data()), header.size()))
                return std::nullopt;
            const auto read = [&](std::size_t at) {
                return static_cast<float>((header[at] << 24) | (header[at + 1] << 16) | (header[at + 2] << 8) | header[at + 3]);
            };
            return Size{read(16), read(20)};
        }
        std::vector<std::wstring> labels;
        std::vector<std::wstring> buttonLabels;
        void Box(Rect r, Color color, float) override
        {
            rectangles.push_back(r);
            rectangleColors.push_back(color);
            boxes.emplace_back(r, color);
        }
        // Where each Text was drawn, with its text and size (labels holds every caption, the Regions' included).
        struct Written
        {
            Rect rect;
            std::wstring text;
            float size{};
        };
        std::vector<Written> written;
        void Text(Rect r, std::wstring text, float size, Color) override
        {
            written.push_back({r, text, size});
            labels.push_back(std::move(text));
        }
        void Image(Rect rect, const std::filesystem::path &path, Color color) override
        {
            rectangles.push_back(rect);
            rectangleColors.push_back(color);
            images.push_back(path);
            imageRectangles.push_back(rect);
        }
        void Region(Rect r, std::function<void()> action) override
        {
            regions.push_back(r);
            actions.push_back(std::move(action));
            selectedButtons.push_back(false);
            buttonLabels.emplace_back();
            labels.emplace_back();
        }
        // A drawing the test expects to succeed; a failed position fails the test with its reason.
        void FailBuild(EditorMessage reason) override
        {
            throw std::runtime_error(std::string(reason.Describe()));
        }
    };

    // A mode's form as the tests see it: every control's text and what pressing, typing or choosing in it runs.
    class RecordingForm final : public IEditorModeForm
    {
      public:
        struct Item
        {
            Rect rect;
            std::wstring text, placeholder;
            bool field{}, lit{}, enabled{true};
            std::optional<std::size_t> chosen;
            std::size_t options{};
            std::string typed;
            Commit commit;
            Click click;
            std::function<void(std::size_t)> choose;
            Step step;
        };
        std::vector<Item> items;
        std::uint64_t generation{1};
        std::size_t resets{};
        Click typedListener, submittedListener;
        // The Inspector of a 16:9 frame at the default divider.
        EditorModeAreas areas = [] {
            EditorModeAreas open;
            open.inspector = Rect{1000, 44, 272, 344};
            return open;
        }();
        [[nodiscard]] EditorModeAreas Areas() const override { return areas; }
        [[nodiscard]] bool Holds(const Id id) const override
        {
            return id.generation == generation && id.index < items.size();
        }
        Id Add(Item item)
        {
            items.push_back(std::move(item));
            return {items.size() - 1, generation};
        }
        Id Label(const Rect rect, std::wstring text, const EditorFormText &) override
        {
            return Add({.rect = rect, .text = std::move(text)});
        }
        Id Field(const Rect rect, std::wstring, bool, Commit commit) override
        {
            return Add({.rect = rect, .field = true, .commit = std::move(commit)});
        }
        Id Value(const Rect rect, std::wstring, const std::wstring &text) override
        {
            return Add({.rect = rect, .text = text});
        }
        Id Button(const Rect rect, std::wstring text, Click click) override
        {
            return Add({.rect = rect, .text = std::move(text), .click = std::move(click)});
        }
        Id PanelButton(const Rect rect, std::wstring text, bool, Click click) override
        {
            return Add({.rect = rect, .text = std::move(text), .click = std::move(click)});
        }
        Id Switch(const Rect row, std::wstring caption, std::function<void(bool)>) override
        {
            return Add({.rect = row, .text = std::move(caption)});
        }
        Id Choice(const Rect row, std::vector<std::wstring> options, std::function<void(std::size_t)> choose) override
        {
            return Add({.rect = row, .options = options.size(), .choose = std::move(choose)});
        }
        Item *Find(const Id id) { return Holds(id) ? &items[id.index] : nullptr; }
        void SetText(const Id id, const std::wstring &text) override
        {
            if (Item *item = Find(id))
            {
                item->text = text;
                item->typed = utf8::ToUtf8Lossy(text);
            }
        }
        void SetChosen(const Id id, const std::size_t index) override
        {
            if (Item *item = Find(id))
                item->chosen = index;
        }
        void SetOn(Id, bool) override {}
        void SetLit(const Id id, const bool lit) override
        {
            if (Item *item = Find(id))
                item->lit = lit;
        }
        void SetPlaceholder(const Id id, const std::wstring &text) override
        {
            if (Item *item = Find(id))
                item->placeholder = text;
        }
        void SetStep(const Id id, Step step) override
        {
            if (Item *item = Find(id))
                item->step = std::move(step);
        }
        [[nodiscard]] std::string Typed(const Id id) const override
        {
            return Holds(id) ? items[id.index].typed : std::string{};
        }
        void OnTyped(Click typed) override { typedListener = std::move(typed); }
        void OnSubmitted(Click submitted) override { submittedListener = std::move(submitted); }
        void SetVisible(Id, bool) override {}
        void SetEnabled(const Id id, const bool enabled) override
        {
            if (Item *item = Find(id))
                item->enabled = enabled;
        }
        void Place(Id, Rect) override {}
        void Reset() override
        {
            items.clear();
            ++generation;
            ++resets;
            typedListener = submittedListener = nullptr;
        }

        // The first control showing text; a test fails without one.
        [[nodiscard]] Item &With(const std::wstring_view text)
        {
            const auto found = std::ranges::find(items, text, &Item::text);
            if (found == items.end())
                throw std::runtime_error("The form shows the text.");
            return *found;
        }
        [[nodiscard]] bool Shows(const std::wstring_view text) const
        {
            return std::ranges::find(items, text, &Item::text) != items.end();
        }
        // The fields from the top-left, in the order they were declared.
        [[nodiscard]] std::vector<Item *> Fields()
        {
            std::vector<Item *> found;
            for (Item &item : items)
                if (item.field)
                    found.push_back(&item);
            return found;
        }
        // Typing as the user does: the text changes, then the listeners hear of it; Enter commits and submits.
        void Type(Item &field, std::string text)
        {
            field.typed = std::move(text);
            if (const Click run = typedListener)
                run();
        }
        void Commit(Item &field)
        {
            Check(!field.commit(field.typed).has_value(), "A typed value is taken.");
        }
        void Enter(Item &field)
        {
            Commit(field);
            if (const Click run = submittedListener)
                run();
        }
        void Press(Item &item)
        {
            Check(item.enabled, "The button is on.");
            const Click run = item.click;
            run();
        }
    };

    // A test-only format adapter demonstrates that the workspace neither
    // constructs ChartEditor nor forces YMP serialization during Save.
    class ProbeDocument final : public IEditorDocument
    {
      public:
        ChartEditor score{MakeEditor(PatternDocument{})};
        bool saved{};
        const PatternDocument &Pattern() const noexcept override
        {
            return score.Pattern();
        }
        const EffectDocument &Effects() const noexcept override
        {
            return score.Effects();
        }
        const std::optional<MusicDocument> &Music() const noexcept override
        {
            return score.Music();
        }
        std::optional<EditError> ReplaceMusic(MusicDocument music) override
        {
            return score.ReplaceMusic(std::move(music));
        }
        std::optional<EditError> ReplaceHeader(PatternDocument header) override
        {
            return score.ReplaceHeader(std::move(header));
        }
        const MusicalTimeline &Timeline() const noexcept override
        {
            return score.Timeline();
        }
        const std::vector<CompiledPatternNote> &Notes() const noexcept override
        {
            return score.Notes();
        }
        bool Dirty() const noexcept override
        {
            return score.Dirty();
        }
        const EffectCommand *ActiveEffect(EffectCommandType type, MusicalPosition position) const override
        {
            return score.ActiveEffect(type, position);
        }
        void NotesInMeasures(std::int64_t begin, std::int64_t end,
                             std::vector<const CompiledPatternNote *> &notes) const override
        {
            score.NotesInMeasures(begin, end, notes);
        }
        void NotesInTimeRange(RhythmTime begin, RhythmTime end,
                              std::vector<const CompiledPatternNote *> &notes) const override
        {
            score.NotesInTimeRange(begin, end, notes);
        }
        std::uint64_t Revision() const noexcept override
        {
            return score.Revision();
        }
        std::optional<EditError> Replace(PatternDocument p, EffectDocument e) override
        {
            return score.Replace(std::move(p), std::move(e));
        }
        std::optional<EditError> AddNote(MusicalPosition p, int key, std::optional<MusicalPosition> end,
                                         std::vector<std::string> extra, std::span<const std::size_t> replaced) override
        {
            return score.AddNote(p, key, end, std::move(extra), replaced);
        }
        std::optional<EditError> ReplaceTiming(std::vector<TimingDirective> timing) override
        {
            return score.ReplaceTiming(std::move(timing));
        }
        std::optional<EditError> ReplaceEffects(EffectDocument effects) override
        {
            return score.ReplaceEffects(std::move(effects));
        }
        std::optional<EditorNoteSelection> FindNote(std::size_t id) const override
        {
            return score.FindNote(id);
        }
        std::optional<EditError> UpdateNote(std::size_t id, PatternNote note, std::optional<MusicalPosition> end) override
        {
            return score.UpdateNote(id, std::move(note), end);
        }
        void DeleteNote(std::size_t order) override
        {
            score.DeleteNote(order);
        }
        std::optional<EditError> SetMeasureLength(std::int64_t measure, Rational length,
                                                  std::optional<std::size_t> replacedTiming) override
        {
            return score.SetMeasureLength(measure, length, replacedTiming);
        }
        std::optional<EditError> Save() override
        {
            saved = true;
            return std::nullopt;
        }
        // A probe has no files, so no records follow it.
        std::optional<std::string> SavedChartVersion() const override
        {
            return std::nullopt;
        }
    };
    class ProbeMode final : public IEditorMode
    {
      public:
        int selected{42};
        mutable int markerCalls{};
        bool failDrawing{};
        // The chart draw meets a position it cannot compute (IEditorModeDrawing::FailBuild).
        bool failPosition{};
        int chartCalls{};
        // How many times the Metadata tab asked for the form's values.
        int metadataShows{};
        std::map<std::string, std::filesystem::path> audioFiles;
        std::optional<std::string> audioFilesError;
        std::string_view Id() const noexcept override
        {
            return "TestOnly";
        }
        EditorDocumentOpen OpenDocument(const GameplayLaunchRequest &) const override
        {
            return std::make_unique<ProbeDocument>();
        }
        void SelectTool(int id) override
        {
            selected = id;
        }
        std::optional<EditorMessage> PlaceNote(IEditorContext &state, MusicalPosition p) override
        {
            if (auto refused = state.AddNote(p, selected))
                return refused;
            state.RequestRebuild();
            return std::nullopt;
        }
        bool HasPendingPlacement() const noexcept override
        {
            return false;
        }
        bool CancelInteraction() noexcept override
        {
            return false;
        }
        void DrawTools(IEditorModeDrawing &canvas, IEditorContext &state,
                       const TextCatalog &) override
        {
            canvas.Text({30, 130, 60, 40}, L"PROBE TOOL");
            canvas.Region({30, 130, 60, 40}, [&state] { state.SelectTool(70); });
        }
        void DrawChart(IEditorModeDrawing &canvas, const IEditorContext &, const TextCatalog &) override
        {
            ++chartCalls;
            // A mode reports a chart it cannot draw as a value (FailBuild); the editor does not catch exceptions.
            if (failDrawing)
                return canvas.FailBuild(EditorMessage::Literal("Injected chart drawing failure."));
            if (failPosition)
                return canvas.FailBuild(EditorMessage::Keyed("Editor.errors.fractionTooFine"));
            // Vertical rectangular lanes instead of Taiko circles/horizontal lane.
            canvas.Box({600, 200, 40, 500}, {.2F, .8F, .4F, 1});
            canvas.Box({650, 200, 40, 500}, {.2F, .4F, .8F, 1});
            canvas.Text({600, 160, 200, 30}, L"PROBE CHART");
        }
        std::optional<EditorMessage> EditScore(IEditorContext &state, Point point, bool erase) override
        {
            if (!erase)
                return PlaceNote(state, {static_cast<std::int64_t>(point.y / 100), {}});
            state.DeleteNote(0);
            return std::nullopt;
        }
        std::optional<EditorMessage> ScrollScore(IEditorContext &state, int direction) override
        {
            return state.SetFirstMeasure(state.Score().firstMeasure + direction);
        }
        void DrawMetadata(IEditorModeDrawing &canvas, const IEditorContext &, const TextCatalog &) override
        {
            canvas.Text({600, 200, 300, 30}, L"PROBE FORMAT METADATA");
        }
        void ShowMetadata(IEditorModeForm &, IEditorContext &, const TextCatalog &) override
        {
            ++metadataShows;
        }
        std::vector<EditorSoundChoice> SoundChoices(const TextCatalog &) const override
        {
            // Key 1 (YME allows 1 and 2); its names are the probe's own.
            return {{1, L"Probe key", L"PROBE SOUND"}};
        }
        std::wstring_view SoundEffectHelp(const TextCatalog &) const override
        {
            return L"PROBE SOUND HELP";
        }
        AudioFileList AudioFiles(const IEditorDocument &, const GameplayLaunchRequest &,
                                 const SkinSetSelection &) const override
        {
            if (audioFilesError)
                return {{}, EditorMessage::Literal(*audioFilesError)};
            return {audioFiles, std::nullopt};
        }
        AudioMarkerList AudioMarkers(const IEditorDocument &) const override
        {
            ++markerCalls;
            return {{{.5, "ProbeCue"}}, std::nullopt};
        }
    };

    void TestVorbisAudioView(ScreenVisual2DManager &visuals, const EngineServices &services,
                             TextCatalog &texts,
                             const std::function<const std::vector<DrawPacket> &()> &packets)
    {
        const auto fixture =
            std::filesystem::path(__FILE__).parent_path().parent_path() / "Rhythm/Fixtures/Audio/OppositePhase.ogg";
        auto mode = std::make_unique<ProbeMode>();
        mode->audioFiles = {{"Music", fixture}, {"ProbeCue", fixture}};
        // The test owns the analysis worker the way the game client does and lends it to the workspace.
        AudioAnalysisWorker analysisWorker;
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const UiTheme &theme = *themeOwner;
        // A song whose sounds cannot be listed shows why and analyses nothing; the next listing analyses.
        ProbeMode &probe = *mode;
        probe.audioFilesError = "Probe YMM does not parse.";
        EditorWorkspace state(skin, std::move(mode), std::make_unique<ProbeDocument>());
        state.InitializeAnalysis(analysisWorker);
        state.UpdateAnalysis();
        Check(state.Status() == EditorMessage::Literal("Probe YMM does not parse.") && !state.Analysis().Running() &&
                  state.Analysis().Data().sounds.empty(),
              "Sounds that cannot be listed must show the reason and start no analysis.");
        probe.audioFilesError.reset();
        state.Analysis().Invalidate();
        state.UpdateAnalysis();
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (state.Analysis().Running() && std::chrono::steady_clock::now() < deadline)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            state.UpdateAnalysis();
        }
        Check(!state.Analysis().Running() && state.Analysis().Data().errors.empty() &&
                  !state.Analysis().Data().sounds.at("Music").frames.empty(),
              "The editor worker must publish real Ogg Vorbis analysis without codec errors.");
        // 8 s to 2 s.
        state.ZoomAudioIn();
        state.ZoomAudioIn();
        Accept(state.Seek(0));
        state.SelectTab(EditorTab::Audio);
        ChartLoadWorkers previewWorkers; // Before the view, which borrows them.
        const auto viewOwner = std::make_unique<EditorView>(visuals, state, texts, skin, theme, previewWorkers);
        EditorView &view = *viewOwner;
        view.Initialize(services);
        visuals.Render({});

        // Inspect the actual waveform and both spectrum tracks after rectangle
        // batches are expanded by the recording renderer, not synthetic FFT data.
        const auto visibleColumns = [&](float top, float bottom, bool waveform)
        {
            return std::ranges::count_if(
                packets(),
                [&](const auto &packet)
                {
                    const auto corner = TransformPoint(
                        {packet.bounds.x, packet.bounds.y + packet.bounds.height, 0}, packet.nodeTransform);
                    const float y = 360 - corner.y;
                    const bool colored = waveform ? packet.color.green > .5F && packet.color.red < .3F
                                                  : packet.color.red > .3F && packet.color.green < .95F;
                    const bool inRows = y >= top && y < bottom;
                    const bool inColumns = corner.x >= 24 - 640 && corner.x < 1256 - 640;
                    const bool inBand = inRows && inColumns;
                    return std::holds_alternative<RectanglePacket>(packet.content) && inBand && colored;
                });
        };
        // Track rows of the 16:9 frame: waveform 1.2, music 1, expected hits .8 of the space below the tools.
        const float unit = (642.0F - 138.0F - 20.0F - 24.0F) / 3;
        const float musicTop = 138 + unit * 1.2F + 36, hitTop = musicTop + unit + 8;
        Check(visibleColumns(138, 138 + unit * 1.2F, true) > 10 && visibleColumns(musicTop, musicTop + unit, false) > 10 &&
                  visibleColumns(hitTop, hitTop + unit * .8F, false) > 10,
              "Ogg Vorbis must draw a waveform, music FFT and hit-sound FFT in the audio tab.");
        view.Shutdown();
        Check(visuals.CanvasCount() == 0, "The Vorbis view must release its canvases.");
    }

    void TestTaikoEditing()
    {
        for (const std::string_view id : {"", "unsupported"})
            Check(CreateEditorMode(id) == nullptr, "Empty or unknown modes must not silently use Taiko tools.");
        Check(CreateEditorMode("Taiko") != nullptr, "The Taiko mode must still open after unknown ones.");
        for (const int id : {1, 2, 3, 4, 5, 11, 12, 13, 14, 15, 16, 17, 18})
        {
            const BuiltInAssets assets = InstallTestAssets();
            SkinSetSelection skin{assets};
            EditorWorkspace state(skin, CreateEditorMode("Taiko"),
                                  MakeEditorPtr(PatternDocument{}));
            state.SelectTool(id);
            Accept(state.PlaceNote({0, {}}));
            const bool isLong = id >= 11;
            Check(state.Mode().HasPendingPlacement() == isLong, "Taiko long-note placement changed.");
            if (isLong)
                Accept(state.PlaceNote({0, {1, 4}}));
            const auto &notes = state.Document().Notes();
            Check(notes.size() == (isLong ? 2 : 1) && notes.front().note.keyType == (id == 18 ? 17 : id),
                  "Taiko tool persisted the wrong note type.");
            if (id == 18)
                Check(notes.front().note.extraData == std::vector<std::string>{"Action=Kat", "TickDivision=16"},
                      "Kat Buzz options changed.");
            const auto markers = state.Mode().AudioMarkers(state.Document()).markers;
            const bool tickRoll = id == 12 || id == 14;
            const bool tickBuzz = id == 17 || id == 18;
            const bool hasTicks = tickRoll || tickBuzz;
            Check(markers.size() == (hasTicks ? 5 : BigOrPurple(id) ? 2 : 1), "Taiko expected-hit count changed.");
            Check(markers.front().sound == (id == 2 || id == 18 ? "Taiko.Kat.Hit"
                                            : id == 4           ? "Taiko.BigKat.FirstHit"
                                            : id == 3           ? "Taiko.BigDon.FirstHit"
                                                                : "Taiko.Don.Hit"),
                  "Taiko hit-sound mapping changed.");
            // The second hit of a big note is the ordinary sound of its colour; Purple's second hit is Kat.
            if (BigOrPurple(id))
                Check(markers.back().sound == (id == 3 ? "Taiko.Don.Hit" : "Taiko.Kat.Hit"),
                      "Taiko second-hit sound changed.");
        }
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        const TestCatalogs catalogs{assets};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"),
                              MakeEditorPtr(PatternDocument{}));
        state.ShowView(ComposeView::Score);
        state.SelectTool(1);
        RecordingCanvas canvas;
        state.Mode().DrawChart(canvas, state, catalogs.Get(Language::Korean));
        Accept(state.Mode().EditScore(state, {ScoreLeft + MeasureWidth * .25F, ScoreY}, false));
        Check(state.Document().Notes().front().note.position.fraction == Rational{1, 4},
              "Score click no longer snaps using quarter-note division.");
        state.Mode().DrawChart(canvas, state, catalogs.Get(Language::Korean));
        Accept(state.Mode().EditScore(state, {ScoreLeft + MeasureWidth * .25F, ScoreY}, true));
        Check(state.Document().Notes().empty(), "Mode-owned note hit testing did not delete the note.");
        state.ShowView(ComposeView::Realtime);
        state.SelectTool(1);
        state.Mode().DrawChart(canvas, state, catalogs.Get(Language::Korean));
        for (const Point outside : {Point{120, LaneY}, {1290, LaneY}, {JudgeX, LaneTop - 1},
                                    {JudgeX, LaneTop + LaneHeight + 1}})
            Accept(state.Mode().EditScore(state, outside, false));
        Check(state.Document().Notes().empty(), "Clicks outside the realtime lane must not place notes.");
        Accept(state.Mode().EditScore(state, {JudgeX, LaneY}, false));
        Check(state.Document().Notes().size() == 1, "A realtime lane click must still place a snapped note.");
        state.Mode().DrawChart(canvas, state, catalogs.Get(Language::Korean));
        Accept(state.Mode().EditScore(state, {120, LaneY}, true));
        Check(state.Document().Notes().size() == 1, "Outside-lane deletion must not affect nearby notes.");
        Accept(state.Mode().EditScore(state, {JudgeX, LaneY}, true));
        Check(state.Document().Notes().empty(), "In-lane realtime deletion stopped working.");
        Accept(state.Seek(123));
        state.SelectTool(11);
        Accept(state.PlaceNote({0, {1, 4}}));
        Check(state.TimeMilliseconds() == 123 && state.Mode().CancelInteraction() &&
                  !state.Mode().HasPendingPlacement(),
              "Realtime long-note placement must preserve time and support cancellation.");
        canvas.rectangles.clear();
        canvas.rectangleColors.clear();
        state.Mode().DrawTools(canvas, state, catalogs.Get(Language::English));
        // The roll's button and its small variants (Roll, Tick Roll) draw a gold long-note body; the buzz body takes its
        // Don/Kat colour (play's note colours). The big ones' bodies are thicker. A balloon is a picture, with no body.
        const auto bodies = [&canvas](float red, float green) {
            return std::ranges::count_if(std::views::iota(std::size_t{}, canvas.rectangles.size()), [&](std::size_t i) {
                const auto &color = canvas.rectangleColors[i];
                const bool wide = canvas.rectangles[i].width >= 20 && canvas.rectangles[i].height < 16;
                return wide && std::abs(color.red - red) < .01F && std::abs(color.green - green) < .01F;
            });
        };
        Check(bodies(1, .64F) == 3 && bodies(.95F, .25F) == 1, "Long-note tool buttons must show a long-note body.");
        canvas.actions.front()();
        state.Mode().DrawChart(canvas, state, catalogs.Get(Language::English));
        Accept(state.Mode().EditScore(state, {700, LaneY}, false));
        Check(state.Document().Notes().empty() && state.TimeMilliseconds() == 123,
              "Clicking empty realtime space with the selection tool must preserve the cursor and place no note.");
    }

    // Score clicks on notes: double-click moves the cursor to the note, Ctrl+click picks notes one by one with the Q
    // side's tools (Copy and Delete then take them; a note tool places instead), and a gold edge of the dragged range
    // moves that edge.
    void TestTaikoScoreInteractions()
    {
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        const TestCatalogs catalogs{assets};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(PatternDocument{}));
        state.ShowView(ComposeView::Score);
        state.SelectTool(1);
        Accept(state.PlaceNote({0, {1, 4}}));
        Accept(state.PlaceNote({0, {3, 4}}));
        const auto &notes = state.Document().Notes();
        const auto firstId = notes.front().note.sourceOrder, secondId = notes.back().note.sourceOrder;
        Check(state.SelectedNoteIds().empty(), "Placing selects nothing.");
        state.SelectTool(0);
        state.SelectNotes({});
        Accept(state.Seek(0));
        RecordingCanvas canvas;
        const auto redraw = [&] { state.Mode().DrawChart(canvas, state, catalogs.Get(Language::Korean)); };
        const auto x = [](Rational fraction) { return ScoreLeft + MeasureWidth * static_cast<float>(fraction.Value()); };
        const Point first{x({1, 4}), ScoreY}, second{x({3, 4}), ScoreY};

        redraw();
        Accept(state.Mode().ActivateScore(state, second));
        const double secondMs = static_cast<double>(state.Document().Timeline().Compile({0, {3, 4}}).count()) / 1000.0;
        Check(state.TimeMilliseconds() == secondMs, "Double-clicking a note must move the cursor to that note.");
        redraw();
        Accept(state.Mode().ActivateScore(state, {x({1, 2}), ScoreY}));
        Check(state.TimeMilliseconds() == secondMs, "Double-clicking empty score space must not move the cursor.");

        redraw();
        Check(state.Mode().ToggleScoreNote(state, first), "Select takes Ctrl+click.");
        redraw();
        state.Mode().ToggleScoreNote(state, second);
        Check(state.SelectedNoteIds() == std::set<std::size_t>{firstId, secondId},
              "Ctrl+click must add each clicked note to the selection.");
        redraw();
        state.Mode().ToggleScoreNote(state, first);
        Check(state.SelectedNoteIds() == std::set<std::size_t>{secondId},
              "Ctrl+click on a selected note must take it out of the selection.");
        state.Mode().ToggleScoreNote(state, {x({1, 2}), ScoreY});
        Check(state.SelectedNoteIds() == std::set<std::size_t>{secondId},
              "Ctrl+click on empty score space must keep the selection.");
        state.SelectTool(1);
        Check(!state.Mode().ToggleScoreNote(state, first) && state.SelectedNoteIds() == std::set<std::size_t>{secondId},
              "With a note tool Ctrl+click is a placement and picks nothing.");
        state.SelectTool(InspectToolId);
        redraw();
        Check(state.Mode().ToggleScoreNote(state, first) &&
                  state.SelectedNoteIds() == std::set<std::size_t>{firstId, secondId},
              "Inspect takes Ctrl+click as Select does.");
        Accept(state.CopySelection());
        Accept(state.DeleteSelection());
        Check(state.Document().Notes().empty(), "Delete takes the notes Ctrl+click picked.");
        Accept(state.Seek(0));
        Check(!state.PasteSelection(false).has_value() && state.Document().Notes().size() == 2,
              "Copy took the notes Ctrl+click picked.");
        state.Undo();
        state.Undo();
        Check(state.Document().FindNote(firstId).has_value() && state.Document().FindNote(secondId).has_value(),
              "Undo brings the two notes back.");
        state.SelectTool(SelectToolId);

        state.SelectNoteRange({0, {1, 8}}, {0, {7, 8}});
        redraw();
        Check(state.Mode().BeginScoreSelection(state, {x({7, 8}), ScoreY}), "The range's end edge must be grabbable.");
        state.Mode().UpdateScoreSelection(state, {x({1, 2}), ScoreY}, true);
        const auto &range = state.NoteSelectionRange();
        Check(range && range->first == MusicalPosition{0, {1, 8}} && range->second == MusicalPosition{0, {1, 2}},
              "Dragging the end edge must move only the end of the range.");
        Check(state.SelectedNoteIds() == std::set<std::size_t>{firstId}, "The moved range must reselect its notes.");
        redraw();
        Check(state.Mode().BeginScoreSelection(state, {x({1, 8}), ScoreY}), "The range's start edge must be grabbable.");
        state.Mode().UpdateScoreSelection(state, {x({5, 8}), ScoreY}, true);
        Check(range && range->first == MusicalPosition{0, {1, 2}} && range->second == MusicalPosition{0, {5, 8}},
              "Dragging the start edge past the end must keep the other edge as the anchor.");
    }

    // Find/Replace: kind, spacing and the drawn blanks must all match; earlier matches keep their notes.
    void TestFindReplacePatterns()
    {
        constexpr int Don = 1, Kat = 2;
        auto chart = MakeEditor(PatternDocument{});
        // Measure 2: _ d d _ (matches). Measure 4: d d d d k (no blank after). Measure 6: k d d _ (no blank before).
        for (const auto &[measure, fraction, key] : std::vector<std::tuple<std::int64_t, Rational, int>>{
                 {1, {1, 8}, Don}, {1, {2, 8}, Don}, {3, {0, 1}, Don}, {3, {1, 8}, Don}, {3, {2, 8}, Don},
                 {3, {3, 8}, Don}, {3, {4, 8}, Kat}, {5, {0, 1}, Kat}, {5, {1, 8}, Don}, {5, {2, 8}, Don}})
            Accept(chart.AddNote({measure, fraction}, key));
        // Cells are Beat division steps of a whole note: 8 = eighth notes.
        NotePattern find{8, 16, 0, 3, {{1, Don}, {2, Don}}};
        auto matches = Found(FindNotePattern(chart, find, std::nullopt));
        Check(matches.size() == 1 && matches.front().begin == Rational{1, 1} && matches.front().notes.size() == 2,
              "1/2 'd d' with blanks around must match only the measure that has those blanks.");
        Check(Found(FindNotePattern(chart, find, std::pair{MusicalPosition{3, {}}, MusicalPosition{8, {}}})).empty(),
              "A selected range must keep matches inside it.");
        // An edge dragged within its own cell leaves the pattern, so the matches stand and nothing is searched again.
        NotePattern window{8, 16, 2, 6, {}};
        const bool held = !MoveWindowEdge(window, true, 2) && !MoveWindowEdge(window, false, 6);
        Check(held && std::pair{window.begin, window.end} == std::pair{2, 6}, "An edge held on its own cell does not move.");
        Check(MoveWindowEdge(window, true, 4) && window.begin == 4, "The begin edge moves to another cell.");
        Check(MoveWindowEdge(window, true, 9) && window.begin == 5 && !MoveWindowEdge(window, true, 9),
              "The begin edge stops a cell before the end, and pressing on past it moves nothing.");
        Check(!MoveWindowEdge(window, false, 1) && window.end == 6, "The end edge stops a cell after the begin edge.");
        Check(MoveWindowEdge(window, false, 8) && window.end == 8, "The end edge moves to a later cell.");

        auto overlap = MakeEditor(PatternDocument{});
        for (const auto fraction : {Rational{0, 1}, Rational{2, 16}, Rational{4, 16}})
            Accept(overlap.AddNote({0, fraction}, Don));
        const NotePattern spaced{16, 16, 0, 2, {{0, Don}, {2, Don}}};
        matches = Found(FindNotePattern(overlap, spaced, std::nullopt));
        Check(matches.size() == 1 && matches.front().begin == Rational{},
              "Matches go from the start and never share a note with an earlier match.");

        // Replace with a longer pattern: d k d over _ d d _, and the kat after it lands on a don outside the window.
        Accept(chart.AddNote({1, {4, 8}}, Don));
        matches = Found(FindNotePattern(chart, find, std::nullopt));
        Check(matches.size() == 1, "A note after the trailing blank must not stop the match.");
        const NotePattern replacement{8, 16, 0, 4, {{1, Don}, {2, Kat}, {3, Don}, {4, Kat}}};
        const auto before = chart.Notes().size();
        const NotePattern blank{8, 16, 0, 4, {}};
        const auto refusedBlank = ReplaceNotePattern(chart, blank, matches);
        const auto *const blankRefusal = std::get_if<EditorMessage>(&refusedBlank);
        Check(blankRefusal != nullptr && *blankRefusal == EditorMessage::Keyed("Editor.errors.replacementEmpty") &&
                  chart.Notes().size() == before,
              "An empty replacement must be refused with a reason and change nothing.");
        Accept(chart.Replace(std::get<PatternDocument>(ReplaceNotePattern(chart, replacement, matches)),
                             chart.Effects()));
        std::vector<std::pair<Rational, int>> measure2;
        for (const auto &note : chart.Notes())
            if (note.note.position.measure == 1)
                measure2.emplace_back(note.note.position.fraction, note.note.keyType);
        std::ranges::sort(measure2);
        Check(measure2 == std::vector<std::pair<Rational, int>>{{{1, 8}, Don}, {{2, 8}, Kat}, {{3, 8}, Don}, {{4, 8}, Kat}},
              "Replace must put the replacement at the window start and replace the note it lands on.");
        chart.Undo();
        Check(chart.Notes().size() == before, "One Undo must restore the replaced notes.");
    }

    // A placement replaces every note whose span shares a position with it (Taiko has
    // one lane). The replacement is one Undo step; the same ordinary note is placed anew too.
    // A long note between its two presses (Score): the body and the end follow the pointer on the Beat grid, faded;
    // the notes it would replace are faded; an end before the start places from the end; Escape and another tool
    // cancel; the placement is one Undo. Over two measures the body runs in both cells.
    void TestLongPlacementPreview()
    {
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        const TestCatalogs catalogs{assets};
        PatternDocument pattern;
        pattern.baseBpm = 120;
        pattern.notes = {{{1, {1, 4}}, 1, 0}, {{1, {3, 4}}, 2, 0}};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(pattern));
        state.ShowView(ComposeView::Score);
        RecordingCanvas canvas;
        const auto draw = [&] {
            canvas.rectangles.clear();
            canvas.rectangleColors.clear();
            canvas.boxes.clear();
            canvas.turned.clear();
            state.Mode().DrawChart(canvas, state, catalogs.Get(Language::English));
        };
        const auto at = [](const std::int64_t measure, const Rational fraction) {
            return Point{ScoreLeft + MeasureWidth * static_cast<float>(measure + fraction.Value()), ScoreY};
        };
        // The parts drawn at alpha: boxes and pictures (heads), and the long notes' turned skin parts.
        const auto alphaBoxes = [&](const float alpha) {
            const auto faded = [alpha](const Color &color) { return std::abs(color.alpha - alpha) < .01F; };
            const auto flat = std::ranges::count_if(canvas.rectangleColors, faded);
            const auto turned =
                std::ranges::count_if(canvas.turned, [&faded](const auto &part) { return faded(part.color); });
            return flat + turned;
        };
        state.SelectTool(11);
        draw();
        Accept(state.Mode().EditScore(state, at(1, {}), false));
        Check(state.Mode().HasPendingPlacement(), "The first press waits for the end.");
        // The pointer at measure 2's 1/2: the body runs from 1 to 2·1/2, both notes on its way faded.
        state.Mode().TrackPointer(state, at(2, {1, 2}));
        draw();
        Check(alphaBoxes(.6F) >= 3, "The body and both ends show, faded, as they would be placed.");
        Check(alphaBoxes(.3F) >= 4, "The notes it would replace show faded.");
        const auto bodyBoxes = alphaBoxes(.6F);
        // Further on, the preview follows; a pointer before the start places from it to the start.
        state.Mode().TrackPointer(state, at(0, {1, 2}));
        draw();
        Check(alphaBoxes(.3F) == 0, "Nothing is in the way before the start.");
        Accept(state.Mode().EditScore(state, at(0, {1, 2}), false));
        const auto &notes = state.Document().Notes();
        Check(notes.size() == 4 && notes.front().note.position == MusicalPosition{0, {1, 2}} &&
                  notes.front().note.keyType == 11,
              "An end before the start places the roll from the end to the start.");
        Check(alphaBoxes(.6F) > 0 && bodyBoxes > 0, "The preview was drawn.");
        state.Undo();
        Check(state.Document().Notes().size() == 2, "One Undo takes the roll back.");
        // Over measures 2 and 3 the body runs in both cells.
        draw();
        Accept(state.Mode().EditScore(state, at(2, {}), false));
        state.Mode().TrackPointer(state, at(3, {3, 4}));
        draw();
        const auto oneRow = alphaBoxes(.6F);
        Check(oneRow >= 4, "Two cells of one row and both ends.");
        // Escape and another tool cancel: no preview is left.
        Check(state.Mode().CancelInteraction() && !state.Mode().HasPendingPlacement(), "Escape cancels the placement.");
        draw();
        Check(alphaBoxes(.6F) == 0 && alphaBoxes(.3F) == 0, "A cancelled placement leaves nothing drawn.");
        Accept(state.Mode().EditScore(state, at(1, {}), false));
        state.SelectTool(1);
        draw();
        Check(!state.Mode().HasPendingPlacement() && alphaBoxes(.6F) == 0, "Another tool cancels the placement.");
        std::cout << "Long placement preview: follows, fades, reverses, two cells, cancels, one Undo passed."
                  << std::endl;
    }

    void TestTaikoPlacementConflicts()
    {
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        const TestCatalogs catalogs{assets};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"),
                              MakeEditorPtr(PatternDocument{}));
        const auto keys = [&state]
        {
            std::vector<std::pair<MusicalPosition, int>> result;
            for (const auto &note : state.Document().Notes())
                result.emplace_back(note.note.position, note.note.keyType);
            return result;
        };
        using Notes = std::vector<std::pair<MusicalPosition, int>>;
        state.SelectTool(1);
        Accept(state.PlaceNote({0, {}}));
        const auto first = state.Document().Notes().front().note.sourceOrder;
        Accept(state.PlaceNote({0, {}}));
        Check(keys() == Notes{{{0, {}}, 1}} && state.Document().Notes().front().note.sourceOrder != first &&
                  state.SelectedNoteIds().empty(),
              "Placing the same note on itself places it anew and selects nothing.");
        state.SelectTool(2);
        Accept(state.PlaceNote({0, {}}));
        Check(keys() == Notes{{{0, {}}, 2}}, "A note placed on an existing note must replace it, not stack.");
        state.Undo();
        Check(keys() == Notes{{{0, {}}, 1}}, "One Undo must restore the replaced note.");
        state.Redo();

        // Ordinary notes on a roll's head, body or tail replace the whole roll.
        for (const MusicalPosition position : {MusicalPosition{1, {}}, MusicalPosition{1, {1, 2}},
                                               MusicalPosition{2, {}}})
        {
            state.SelectTool(11);
            Accept(state.PlaceNote({1, {}}));
            Accept(state.PlaceNote({2, {}}));
            state.SelectTool(1);
            Accept(state.PlaceNote(position));
            Check(keys() == Notes{{{0, {}}, 2}, {position, 1}},
                  "An ordinary note touching a roll must replace the entire roll.");
            state.Undo();
            Check(state.Document().Notes().size() == 3, "One Undo must restore both roll endpoints.");
            state.Undo();
        }

        // A roll replaces the notes it covers, including one on its endpoints.
        state.SelectTool(1);
        Accept(state.PlaceNote({3, {}}));
        Accept(state.PlaceNote({3, {1, 2}}));
        Accept(state.PlaceNote({4, {}}));
        Accept(state.PlaceNote({5, {}}));
        state.SelectTool(11);
        Accept(state.PlaceNote({4, {}}));
        Accept(state.PlaceNote({3, {}}));
        Check(keys() == Notes{{{0, {}}, 2}, {{3, {}}, 11}, {{4, {}}, 11}, {{5, {}}, 1}},
              "A new roll must replace every note between and on its endpoints.");
        state.Undo();
        Check(state.Document().Notes().size() == 5, "One Undo must restore every note the roll replaced.");
        state.Redo();
        state.SelectTool(12);
        Accept(state.PlaceNote({3, {1, 2}}));
        Accept(state.PlaceNote({5, {}}));
        Check(keys() == Notes{{{0, {}}, 2}, {{3, {1, 2}}, 12}, {{5, {}}, 12}},
              "A roll overlapping another roll must replace it.");
        // Play drops a long note that starts on the end of an earlier one (GAME-06), so an edit that would make one
        // is refused; a start after that end is accepted.
        Check(CheckPlacement(state.Document(), {5, {}}, 11, MusicalPosition{6, {}}).has_value(),
              "A long note starting on the end of another must be refused.");
        Check(!CheckPlacement(state.Document(), {5, {1, 4}}, 11, MusicalPosition{6, {}}).has_value(),
              "A long note starting after the end of another must be accepted.");
        Check(CheckPlacement(state.Document(), {2, {}}, 11, MusicalPosition{3, {1, 2}}).has_value(),
              "A long note ending on the start of another must be refused.");
        // Play also drops a long note whose ticks cannot be computed exactly (each end is fine in measure 0: 1/2^62 and
        // 1/3, not their difference), so placing one is refused too.
        const auto ticks =
            CheckPlacement(state.Document(), {0, {1, 4611686018427387904}}, 12, MusicalPosition{0, {1, 3}});
        Check(ticks && ticks->Key() == "Editor.errors.longNoteTicks",
              "A long note whose ticks cannot be computed must be refused.");

        // A zero-length second click is still rejected and keeps the first endpoint.
        const auto kept = state.Document().Revision();
        state.SelectTool(11);
        Accept(state.PlaceNote({6, {}}));
        const bool rejected = state.PlaceNote({6, {}}).has_value();
        Check(rejected && state.Document().Revision() == kept && state.Mode().HasPendingPlacement(),
              "Failed second endpoint must preserve the document and remain available for correction.");
        state.Mode().CancelInteraction();
        Accept(state.SetFirstMeasure(MaximumMeasureCount - 1));
        RecordingCanvas canvas;
        state.Mode().DrawChart(canvas, state, catalogs.Get(Language::Korean));
        state.ShowView(ComposeView::Realtime);
        Accept(state.Seek(state.Document().Timeline().Compile({MaximumMeasureCount - 1, {}}).count() / 1000.0));
        state.Mode().DrawChart(canvas, state, catalogs.Get(Language::Korean));
    }

    // Positions a command makes from input are refused with the chart's or the arithmetic's words and change nothing:
    // a paste past the last measure, a copy or a search over fractions whose difference has no 64-bit value.
    void TestCheckedPositions()
    {
        constexpr int Don = 1;
        const Rational finest{1, std::int64_t{1} << 62};
        PatternDocument source;
        source.baseBpm = 120;
        for (const auto &position : {MusicalPosition{0, finest}, MusicalPosition{0, {1, 3}}, MusicalPosition{2, {}},
                                     MusicalPosition{2, {1, 2}}})
            source.notes.push_back({.position = position, .keyType = Don, .sourceOrder = source.notes.size()});
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(source));
        const auto &document = state.Document();
        state.SelectNoteRange({2, {}}, {2, {1, 2}});
        Accept(state.CopySelection());
        // The two notes alone, so the copy starts at 1/2^62: 1/3 - 1/2^62 has no 64-bit fraction. The copy is
        // refused and the last copy stays.
        state.SelectNotes(std::vector<std::size_t>{0, 1});
        Check(state.CopySelection() == EditorMessage::Keyed("Editor.errors.rationalAddition"),
              "A copy whose offsets overflow must be refused with the reason.");
        const auto revision = document.Revision();
        // The kept copy is half a whole note long: from 3/4 of the last measure it would end past it.
        Accept(state.Seek(document.Timeline().Compile({MaximumMeasureCount - 1, {3, 4}}).count() / 1000.0));
        const auto pastLast = state.PasteSelection(false);
        const auto *const beyond = pastLast ? std::get_if<EditorMessage>(&*pastLast) : nullptr;
        // The sum lands past every measure, so the position search refuses it (TryPositionAtWholeNotes).
        const std::string pastLastReason =
            "A paste past the last measure must be refused with the reason, not: " +
            std::string(beyond != nullptr ? beyond->Describe() : "nothing");
        Check(beyond != nullptr && *beyond == EditorMessage::Literal("Beat is beyond 100,000 measures."),
              pastLastReason.c_str());
        Check(document.Revision() == revision && document.Notes().size() == source.notes.size(),
              "A refused paste must change nothing.");
        // The same copy still pastes where it fits, so the refusal kept the clipboard.
        Accept(state.Seek(document.Timeline().Compile({MaximumMeasureCount - 1, {}}).count() / 1000.0));
        Accept(state.PasteSelection(false));
        Check(document.Notes().size() == source.notes.size() + 2, "The kept copy pastes in the last measure.");
        // A search whose window starts 1/3 before the finest note cannot compute it, and says why.
        const NotePattern thirds{3, 6, 0, 2, {{1, Don}}};
        const auto found = FindNotePattern(document, thirds, std::nullopt);
        const auto *const unsearched = std::get_if<EditorMessage>(&found);
        Check(unsearched != nullptr && *unsearched == EditorMessage::Keyed("Editor.errors.rationalAddition"),
              "A search whose window overflows must be refused with the reason.");
        // At a very slow tempo a whole note lasts 2.4e14 us, so measure 65,536's line lies past the clock: a time
        // between measure 32,768's line and the clock's end sends the measure search over it.
        PatternDocument slow;
        slow.baseBpm = 1e-6;
        EditorWorkspace slowState(skin, CreateEditorMode("Taiko"), MakeEditorPtr(slow));
        const auto slowTime = slowState.TimeMilliseconds();
        Check(slowState.Seek(8.5e15) ==
                  EditorMessage::Literal("Compiled chart time exceeds the microsecond clock range."),
              "A seek whose measure search meets a line off the clock must be refused with the chart's reason.");
        Check(slowState.TimeMilliseconds() == slowTime, "A refused seek leaves the cursor where it was.");
    }

    // Score rows start at measure 1 and at each YMP system break (---), then every four measures.
    // The --- toggle starts a row at the cursor's measure or removes that break, as one Undo step.
    // No edit makes an ordinary note at the time a long note ends (user decision): not a property edit, whichever line
    // comes first, nor a block that brings the pair along. One that a hand-written chart has stays, and stays editable.
    void TestNotesAtLongNoteEnds()
    {
        constexpr int Don = 1, Kat = 2, Roll = 11;
        constexpr std::size_t PairHead = 0, PairDon = 2, SecondHead = 3, LateDon = 5;
        const MusicalPosition PairEnd{0, {1, 2}}, SecondEnd{2, {1, 2}}, Late{2, {3, 4}}, DelayedEnd{4, {1, 4}},
            Delayed{4, {3, 8}};
        PatternDocument source;
        source.baseBpm = 120;
        const auto add = [&source](const MusicalPosition position, const int key, const int action)
        { source.notes.push_back({.position = position, .keyType = key, .actionType = action, .sourceOrder = source.notes.size()}); };
        add({0, {}}, Roll, 1);
        add(PairEnd, Roll, 2);
        add(PairEnd, Don, 0); // Written by hand: the end of the first roll.
        add({2, {}}, Roll, 1);
        add(SecondEnd, Roll, 2);
        add(Late, Don, 0);
        add({4, {}}, Roll, 1);
        add(DelayedEnd, Roll, 2);
        // 250 ms taken back at 3/8: the beats 1/4 and 3/8 of this measure fall on one time.
        source.timing.push_back({Delayed, TimingDirectiveType::DelayMilliseconds, -250});

        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(source));
        const auto &document = state.Document();
        Check(document.Timeline().Compile(DelayedEnd) == document.Timeline().Compile(Delayed),
              "The delay must put both positions on one time.");
        const auto refuses = [&document](const MusicalPosition position, const int key,
                                         const std::optional<MusicalPosition> end = {},
                                         const std::optional<std::size_t> edited = {})
        { return CheckPlacement(document, position, key, end, edited).has_value(); };

        Check(refuses(SecondEnd, Don, {}, LateDon), "A note after the end's line must not move onto that end.");
        Check(refuses(SecondEnd, Don, {}, PairDon), "Nor may one before it.");
        Check(refuses({2, {}}, Roll, Late, SecondHead), "A long note's end must not move onto a note.");
        Check(refuses(Delayed, Don), "Another position at the same time is the same conflict.");
        Check(!refuses({2, {5, 8}}, Don, {}, LateDon) && !refuses({2, {}}, Roll, MusicalPosition{2, {5, 8}}, SecondHead),
              "Moves next to each other stay allowed.");
        Check(!refuses(PairEnd, Kat, {}, PairDon) && !refuses({0, {}}, Roll, PairEnd, PairHead) &&
                  !refuses({0, {1, 8}}, Roll, PairEnd, PairHead),
              "A pair the chart already has must not stop other edits of its notes.");

        // A copied block with the pair inside is refused whole, with the place of the note.
        state.SelectNoteRange({0, {}}, PairEnd);
        Accept(state.CopySelection());
        Accept(state.Seek(document.Timeline().Compile({6, {}}).count() / 1000.0));
        const auto text = ChartEditor::WritePattern(document.Pattern());
        const auto revision = document.Revision();
        for (const bool blanks : {false, true})
        {
            const auto refused = state.PasteSelection(blanks);
            const auto *note = refused ? std::get_if<EditorWorkspace::RefusedNote>(&*refused) : nullptr;
            Check(note != nullptr && note->position == MusicalPosition{6, {1, 2}},
                  "Pasting a note on its own roll's end must be refused at its position.");
            Check(document.Revision() == revision && !document.CanUndo() &&
                      ChartEditor::WritePattern(document.Pattern()) == text,
                  "A refused paste must leave the chart and its history as they were.");
        }
        // Without the pair the same paste works, though the chart still has its own.
        state.SelectNoteRange({2, {}}, SecondEnd);
        Accept(state.CopySelection());
        Accept(state.PasteSelection(false));
        Check(document.Notes().size() == source.notes.size() + 2, "A roll alone is pasted.");
        // Pasted over the note that stood there, it replaces it as any overlap does.
        Accept(state.Seek(document.Timeline().Compile({2, {1, 4}}).count() / 1000.0));
        Accept(state.PasteSelection(false));
        Check(std::ranges::none_of(document.Notes(), [](const auto &note) { return note.note.sourceOrder == LateDon; }),
              "A roll whose end lands on a note replaces the note.");
        state.Undo();
        state.Undo();

        // The pattern replacement goes the same way; here its note lands on the end's time from another position.
        auto replaced = document.Pattern();
        replaced.notes.push_back({.position = Delayed, .keyType = Don, .sourceOrder = 100});
        const auto refused = state.ReplaceNotes(std::move(replaced));
        Check(refused && std::get<EditorWorkspace::RefusedNote>(*refused).position == Delayed,
              "A replacement on a long note's end must be refused at its position.");
        // A block that brings a long note whose ticks cannot be computed is refused at its head.
        auto untimed = document.Pattern();
        const MusicalPosition tinyHead{0, {1, 4611686018427387904}};
        untimed.notes.push_back({.position = tinyHead, .keyType = 12, .actionType = 1, .sourceOrder = 200});
        untimed.notes.push_back({.position = {0, {1, 3}}, .keyType = 12, .actionType = 2, .sourceOrder = 201});
        const auto ticksRefused = state.ReplaceNotes(std::move(untimed));
        const auto *ticksNote = ticksRefused ? std::get_if<EditorWorkspace::RefusedNote>(&*ticksRefused) : nullptr;
        Check(ticksNote != nullptr && ticksNote->position == tinyHead &&
                  ticksNote->formatKey == "Editor.longNoteTicksFormat",
              "A replacement bringing a long note without exact ticks must be refused at its head.");
        TextCatalog texts(assets);
        std::set<std::wstring> messages;
        for (const auto language : {Language::English, Language::Korean, Language::Japanese})
        {
            texts.SetLanguage(language);
            for (const auto *key : {"Editor.noteAtLongEndFormat", "Editor.longNoteTicksFormat"})
            {
                const auto message = texts.Format(key, 7, std::wstring(L"1/2"));
                Check(message.find(L"7") != std::wstring::npos && message.find(L"1/2") != std::wstring::npos,
                      "The message must name the measure and the beat in every language.");
                messages.insert(message);
            }
        }
        Check(messages.size() == 6, "Each language must have its own text.");

        // A timing edit moves times, not notes, so it is never refused for this.
        auto plain = source;
        plain.timing.clear();
        plain.notes.push_back({.position = Delayed, .keyType = Don, .sourceOrder = plain.notes.size()});
        EditorWorkspace timed(skin, CreateEditorMode("Taiko"), MakeEditorPtr(plain));
        Accept(timed.WriteTiming(source.timing.front()));
        Check(timed.Document().Notes().size() == plain.notes.size(), "The timing edit keeps every note.");
    }

    void TestScoreSystemBreaks()
    {
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        const TestCatalogs catalogs{assets};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(PatternDocument{}));
        state.ShowView(ComposeView::Score);
        const auto seekMeasure = [&state](std::int64_t measure) {
            Accept(state.Seek(static_cast<double>(state.Document().Timeline().Compile({measure, {}}).count()) / 1000.0 + 1));
        };
        seekMeasure(2);
        Check(!std::get<bool>(state.HasSystemBreakAtCursor()), "A new chart has no system breaks.");
        Accept(state.ToggleSystemBreak());
        Check(state.Document().Pattern().systemBreakMeasures == std::vector<std::int64_t>{2} &&
                  std::get<bool>(state.HasSystemBreakAtCursor()),
              "The --- toggle must make the cursor's measure start a score row.");
        Check(ChartEditor::WritePattern(state.Document().Pattern()).find("\n---\n") != std::string::npos,
              "A system break must be saved as --- in the YMP.");

        // Row 1 now holds measures 1-2 only: a click where measure 3 used to be places nothing.
        Accept(state.Seek(0));
        state.SelectTool(1);
        RecordingCanvas canvas;
        state.Mode().DrawChart(canvas, state, catalogs.Get(Language::Korean));
        Accept(state.Mode().EditScore(state, {ScoreLeft + MeasureWidth * 1.25F, ScoreY}, false));
        Check(state.Document().Notes().size() == 1 && state.Document().Notes().front().note.position.measure == 1,
              "Measure 2 must still sit second in the first row.");
        state.Mode().DrawChart(canvas, state, catalogs.Get(Language::Korean));
        Accept(state.Mode().EditScore(state, {ScoreLeft + MeasureWidth * 2.25F, ScoreY}, false));
        Check(state.Document().Notes().size() == 1, "The row must end before the system break.");

        state.Undo();
        state.Undo();
        Check(state.Document().Pattern().systemBreakMeasures.empty(), "One Undo must remove the system break.");
        state.Redo();
        seekMeasure(2);
        Accept(state.ToggleSystemBreak());
        Check(state.Document().Pattern().systemBreakMeasures.empty(), "The toggle must remove an existing break.");
        seekMeasure(0);
        const bool rejected = state.ToggleSystemBreak().has_value();
        Check(rejected, "Measure 1 always starts a row and takes no system break.");
    }

    // Score rows and the view's rules (ChartEditor.md, Score): a row's number and first measure with system breaks up to
    // the last measure, each zoom step keeping the point under its anchor, the view kept on the content (a narrower
    // score in the middle), and when the view goes to the cursor's row.
    void TestScoreViewRules()
    {
        using namespace taiko_editor_layout;
        const std::vector<std::int64_t> breaks{2, 7, 8};
        for (std::int64_t m = 0; m < 40; ++m)
            Check(ScoreRowMeasure(breaks, ScoreRowIndex(breaks, m)) == ScoreRowStart(breaks, m),
                  "A row's number and its first measure must agree with ScoreRowStart.");
        // Rows: 1-2 | 3-6 | 7 | 8 | 9-12 | 13-16 (measures counted from 1).
        Check(ScoreRowIndex(breaks, 1) == 0 && ScoreRowIndex(breaks, 2) == 1, "Measure 3 starts the second row.");
        Check(ScoreRowIndex(breaks, 6) == 2 && ScoreRowIndex(breaks, 7) == 3, "Measures 7 and 8 have rows of their own.");
        Check(ScoreRowIndex(breaks, 12) == 5 && ScoreRowMeasure(breaks, 5) == 12, "Four measures a row after the breaks.");
        const auto last = MaximumMeasureCount - 1;
        Check(ScoreRowMeasure(breaks, ScoreRowIndex(breaks, last)) == ScoreRowStart(breaks, last),
              "The last measure's row must be found without counting rows one by one.");

        using namespace taiko_score;
        const Point anchor{300, 200};
        const auto under = [&anchor](const Viewport &view) {
            const float zoom = view.Zoom();
            return std::pair{view.x + anchor.x / zoom, (view.y + anchor.y / zoom - taiko_score::PadY) / RowsAt(zoom).pitch};
        };
        const auto same = [](const std::pair<double, double> a, const std::pair<double, double> b) {
            return std::abs(a.first - b.first) < 1e-6 && std::abs(a.second - b.second) < 1e-6;
        };
        Viewport view;
        view.y = 500;
        const auto point = under(view);
        int steps = 0;
        for (; view.ZoomBy(-1, anchor); ++steps)
            Check(same(under(view), point), "Zooming out must keep the score's point under the anchor.");
        Check(steps == 2 && view.Zoom() == .5F, "Two steps out reach 50%.");
        for (steps = 0; view.ZoomBy(1, anchor); ++steps)
            Check(same(under(view), point), "Zooming in must keep the score's point under the anchor.");
        Check(steps == 5 && view.Zoom() == 3, "Five steps in reach 300% and stop there.");
        view = Viewport{};
        view.zoom = 0;
        view.y = 1e9;
        view.Clamp({968, 608}, 5000);
        Check(view.x == (968 - 968 * 2) * .5 && view.y == 5000 - 608 * 2,
              "At 50% the score stands in the middle and the view stops at the content's end.");

        // Rows 0-8 in view, then rows 30-38 after the user scrolled, then rows 19-27; row 27 is cut at the bottom.
        std::int64_t top = 0, bottom = 8;
        bool cutBottom = false;
        const auto inView = [&](const std::int64_t row, const bool whole) {
            const bool shown = row >= top && row <= bottom;
            return whole && cutBottom ? shown && row < bottom : shown;
        };
        RowFollow follow;
        Check(!follow.Reveal(0, 0, inView) && !follow.Reveal(8, 0, inView), "Playback inside the view keeps it.");
        Check(follow.Reveal(9, 0, inView), "Playback leaving the view from a shown row follows the next row.");
        top = 30;
        bottom = 38;
        Check(!follow.Reveal(10, 0, inView) && !follow.Reveal(11, 0, inView),
              "Playback does not take the view the user moved elsewhere.");
        Check(follow.Reveal(20, 1, inView), "A seek of the user's shows the cursor's row.");
        top = 19;
        bottom = 27;
        Check(!follow.Reveal(21, 1, inView), "Playback inside the view keeps it.");
        Check(follow.Reveal(28, 1, inView), "Playback leaving a shown row for one outside follows it.");
        follow.row = 26;
        cutBottom = true;
        follow.hold = true;
        Check(!follow.Reveal(27, 2, inView), "A press on a cut row moves the cursor and keeps the view.");
        Check(follow.Reveal(27, 3, inView), "A seek to a row only partly in view shows it whole.");
    }

    // Score view (L9) through the mode as the Compose tab drives it: the strip and Alt+drag move only the view; a press
    // on the score, also on a row cut at the view's top, moves the cursor and keeps the view; a seek shows the cursor's
    // row; at every zoom step the left half of a note on a bar line and a long note's body are pressed where they are
    // drawn; Ctrl+wheel keeps the point under the pointer; the view survives a trip to Realtime. Short stress: Beat
    // 1/1024 at 50% stays under a packet bound, and 200 zoom and scroll swings to both ends.
    void TestScoreScrollAndZoom(const BuiltInAssets &assets, const TestCatalogs &catalogs)
    {
        using namespace taiko_score;
        constexpr int Don = 1, Roll = 11;
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 120;
        const auto add = [&pattern](const MusicalPosition position, const int key, const int action) {
            pattern.notes.push_back(
                {.position = position, .keyType = key, .actionType = action, .sourceOrder = pattern.notes.size()});
        };
        add({1, {}}, Don, 0); // On the bar line between measures 1 and 2.
        add({0, {1, 4}}, Roll, 1); // In the first measure: in view at every zoom step.
        add({0, {3, 4}}, Roll, 2);
        add({80, {}}, Don, 0); // The chart runs to row 21.
        SkinSetSelection skin{assets};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(pattern));
        state.ShowView(ComposeView::Score);
        state.SelectTool(0);
        const auto &notes = state.Document().Notes();
        const std::size_t rollId = notes.front().note.sourceOrder, donId = notes[2].note.sourceOrder;
        const auto redraw = [&] {
            RecordingCanvas canvas;
            state.Mode().DrawChart(canvas, state, catalogs.Get(Language::English));
            return canvas.rectangles.size();
        };
        constexpr Rect area = editor_layout::ScorePlaces(editor_layout::BaseWidth).score;
        const float indent = std::round(taiko_score::LaneHeight * .5F * BigShare + 4);
        const float cell = (area.width - taiko_score::PadX * 2 - indent * 2) / taiko_editor_layout::MeasuresPerRow;
        const auto scroll = [&] {
            const auto shown = state.Mode().ScoreScroll();
            if (!shown)
                throw std::runtime_error("The score must report its scroll once drawn.");
            return *shown;
        };
        // A point of the score on screen: column, fraction of the measure, row; the view not moved sideways.
        const auto at = [&](const int column, const float fraction, const std::int64_t row) {
            const auto shown = scroll();
            const auto zoom = static_cast<float>(area.height / shown.view);
            const auto rows = RowsAt(zoom);
            const float left = zoom < 1 ? (area.width - area.width / zoom) * .5F : 0;
            const float x = taiko_score::PadX + indent + cell * (static_cast<float>(column) + fraction);
            const double y = RowTop(row, rows) + rows.numberHeight + taiko_score::LaneHeight * .5;
            return Point{area.x + (x - left) * zoom, area.y + static_cast<float>((y - shown.offset) * zoom)};
        };
        const auto picks = [&](const Point point, const std::size_t id) {
            state.SelectNotes({});
            Accept(state.Mode().EditScore(state, point, false));
            // A long note is picked with its tail.
            const bool picked = state.SelectedNoteIds().contains(id);
            state.SelectNotes({});
            redraw();
            return picked;
        };

        redraw();
        Check(scroll().offset == 0 && scroll().view == area.height && scroll().row == 62,
              "The score opens at 100% from its top: rows 62 apart, 608 in view.");
        const double opened = state.TimeMilliseconds();
        const auto scoreRevision = state.Revisions().Of(EditorChange::Score);
        state.Mode().ScrollScoreView(state, scroll().row * 10);
        redraw();
        Check(scroll().offset == 620 && state.TimeMilliseconds() == opened,
              "The strip moves the view and leaves the cursor.");
        Check(state.Revisions().Of(EditorChange::Score) != scoreRevision, "Moving the view redraws the score.");

        // Row 10 (measures 41-44) cut at the top: a press on its lane moves the cursor there and keeps the view.
        const RowGeometry rows = RowsAt(1);
        state.Mode().ScrollScoreView(state, RowTop(10, rows) + 31);
        redraw();
        const double cut = scroll().offset;
        Accept(state.Mode().EditScore(state, at(1, .5F, 10), false));
        redraw();
        const double pressed = state.Document().Timeline().Compile({41, {1, 2}}).count() / 1000.0;
        Check(state.TimeMilliseconds() == pressed && scroll().offset == cut,
              "A press on a cut row moves the cursor and not the view.");
        Accept(state.Seek(0));
        redraw();
        Check(scroll().offset == 0, "A seek shows the cursor's row.");

        // Every zoom step from 50% up: the note on the bar line by its left half, the roll by its body.
        const Point corner{area.x, area.y};
        state.Mode().ZoomScoreView(state, -1, corner);
        state.Mode().ZoomScoreView(state, -1, corner);
        for (std::size_t step = 0; step < Zooms.size(); ++step)
        {
            redraw();
            Check(scroll().view == area.height / Zooms[step], "Each zoom step shows its share of the area.");
            const float radius = taiko_score::LaneHeight * .5F * NormalShare * Zooms[step];
            const Point bar = at(1, 0, 0);
            Check(picks({bar.x - radius * .6F, bar.y}, donId), "The left half of a note on a bar line picks it.");
            Check(picks(at(0, .5F, 0), rollId), "A long note's body picks its head.");
            state.Mode().ZoomScoreView(state, 1, corner);
        }
        // Ctrl+wheel at a note: after the step the note is still under the pointer.
        Accept(state.Seek(0));
        while (scroll().view != area.height)
        {
            state.Mode().ZoomScoreView(state, -1, corner);
            redraw();
        }
        const Point don = at(1, 0, 0);
        state.Mode().ZoomScoreView(state, 1, don);
        redraw();
        Check(picks(don, donId), "A zoom at the pointer keeps the note under it.");
        state.Mode().PanScoreView(state, {0, -100});
        redraw();
        const auto moved = scroll();
        Check(moved.offset > 0 && state.TimeMilliseconds() == 0, "Alt+drag moves the view and not the cursor.");
        state.ShowView(ComposeView::Realtime);
        redraw();
        state.ShowView(ComposeView::Score);
        redraw();
        Check(scroll().offset == moved.offset && scroll().view == moved.view, "The view survives a trip to Realtime.");

        // Seeking the last note shows its row; the score runs past it.
        Accept(state.Seek(state.Document().Timeline().Compile({80, {}}).count() / 1000.0));
        redraw();
        const auto end = scroll();
        const auto shownRows = RowsAt(static_cast<float>(area.height / end.view));
        Check(end.content > RowTop(21, shownRows) && end.offset <= RowTop(20, shownRows) &&
                  end.offset + end.view > RowTop(20, shownRows),
              "The score reaches past the last note and shows its row.");

        // Beat 1/1024 at 50%: the ticks closer than 3 pixels are left out.
        Accept(state.SetDivision(1024));
        for (int i = 0; i < 6; ++i)
            state.Mode().ZoomScoreView(state, -1, std::nullopt);
        const auto started = std::chrono::steady_clock::now();
        const std::size_t packets = redraw();
        const auto drawMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
        Check(packets < 20'000, "Beat 1/1024 at 50% must not draw every tick.");
        const auto swing = std::chrono::steady_clock::now();
        for (int i = 0; i < 200; ++i)
        {
            for (int step = 0; step < 6; ++step)
                state.Mode().ZoomScoreView(state, i % 2 == 0 ? 1 : -1, std::nullopt);
            state.Mode().ScrollScoreView(state, i % 2 == 0 ? 1e12 : -1e12);
            redraw();
        }
        const auto swingMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - swing).count();
        Check(scroll().offset == 0 || scroll().offset + scroll().view >= scroll().content - 1e-6,
              "The view stays on the content after the swings.");
        std::cout << "Score view: rows, follow, strip, cut-row press, seek, zoom steps, Ctrl+wheel anchor, Alt+drag, "
                     "Realtime trip passed; 1/1024 at 50% "
                  << packets << " packets in " << drawMs << " ms, 200 swings in " << swingMs << " ms." << std::endl;
    }

    // Short stress: the score's draw with many notes at 50% and Beat 1/1024 (time a draw, packets).
    void TimeScoreDraw(const BuiltInAssets &assets, const TestCatalogs &catalogs)
    {
        const auto key = [](TaikoNoteType type) { return static_cast<int>(type); };
        SkinSetSelection skin{assets};
        // Many notes at 50% with Beat 1/1024: 64 measures of sixteenths, a tick roll every fourth measure.
        PatternDocument dense;
        dense.mode = "Taiko";
        dense.baseBpm = 120;
        for (std::int64_t m = 0; m < 64; ++m)
        {
            const auto put = [&dense](const MusicalPosition position, const int type, const int action) {
                dense.notes.push_back(
                    {.position = position, .keyType = type, .actionType = action, .sourceOrder = dense.notes.size()});
            };
            if (m % 4 == 3)
            {
                put({m, {}}, key(TaikoNoteType::TickRoll), 1);
                put({m, {3, 4}}, key(TaikoNoteType::TickRoll), 2);
                continue;
            }
            for (int q = 0; q < 16; ++q)
                put({m, {q, 16}}, key(q % 3 == 0 ? TaikoNoteType::Kat : TaikoNoteType::Don), 0);
        }
        EditorWorkspace many(skin, CreateEditorMode("Taiko"), MakeEditorPtr(dense));
        many.ShowView(ComposeView::Score);
        Accept(many.SetDivision(1024));
        for (int step = 0; step < 2; ++step)
            many.Mode().ZoomScoreView(many, -1, std::nullopt);
        RecordingCanvas warm;
        many.Mode().DrawChart(warm, many, catalogs.Get(Language::English));
        constexpr int Draws = 20;
        const auto started = std::chrono::steady_clock::now();
        std::size_t packets = 0;
        for (int i = 0; i < Draws; ++i)
        {
            // One canvas, emptied for each draw, as a surface is redrawn.
            warm.rectangles.clear();
            warm.rectangleColors.clear();
            warm.boxes.clear();
            warm.images.clear();
            warm.imageRectangles.clear();
            warm.labels.clear();
            warm.turned.clear();
            many.Mode().DrawChart(warm, many, catalogs.Get(Language::English));
            packets = warm.rectangles.size() + warm.turned.size();
        }
        const auto drawMs =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count() / Draws;
        std::cout << "Score draw: " << dense.notes.size() << " notes at 50% and Beat 1/1024: " << packets << " packets in " << drawMs
                  << " ms a draw." << std::endl;
    }

    // Score and Realtime draw notes with the skin's pictures, long notes as play joins them (L9b): the head, the body
    // turned across the lane from the head's centre to the end in the note's colour with its overlay, the tail half a
    // head before the end (none for a balloon), the ticks (dots, diamonds for a buzz), all at the skin's sizes against
    // the head; big rolls with the big parts; at 50% and 300% the parts scale with the heads; a skin without the
    // long-note pictures draws the Default Skin's.
    void TestScoreSkinNotes(const BuiltInAssets &assets, const TestCatalogs &catalogs)
    {
        const auto key = [](TaikoNoteType type) { return static_cast<int>(type); };
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 120;
        const auto add = [&pattern](const MusicalPosition position, const int type, const int action) {
            pattern.notes.push_back(
                {.position = position, .keyType = type, .actionType = action, .sourceOrder = pattern.notes.size()});
        };
        add({0, {}}, key(TaikoNoteType::Don), 0);
        add({0, {1, 4}}, key(TaikoNoteType::Roll), 1);
        add({0, {1, 2}}, key(TaikoNoteType::Roll), 2);
        add({1, {}}, key(TaikoNoteType::BigRoll), 1);
        add({1, {1, 2}}, key(TaikoNoteType::BigRoll), 2);
        add({2, {}}, key(TaikoNoteType::TickRoll), 1);
        add({2, {1, 2}}, key(TaikoNoteType::TickRoll), 2);
        add({3, {}}, key(TaikoNoteType::Balloon), 1);
        add({3, {1, 4}}, key(TaikoNoteType::Balloon), 2);
        add({3, {1, 2}}, key(TaikoNoteType::Buzz), 1);
        add({3, {3, 4}}, key(TaikoNoteType::Buzz), 2);
        SkinSetSelection skin{assets};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(pattern));
        state.ShowView(ComposeView::Score);
        state.SelectTool(0);
        RecordingCanvas canvas;
        const auto parts = [&](const std::wstring_view file) {
            std::vector<RecordingCanvas::Turned> found;
            for (const auto &part : canvas.turned)
                if (part.path.filename() == file)
                    found.push_back(part);
            return found;
        };
        const auto same = [](float a, float b) { return std::abs(a - b) < .01F; };
        const float normal = taiko_score::LaneHeight * taiko_score::NormalShare;
        const float big = taiko_score::LaneHeight * taiko_score::BigShare;
        const auto x = [](std::int64_t measure, float fraction) {
            return ScoreLeft + MeasureWidth * (static_cast<float>(measure) + fraction);
        };
        state.Mode().DrawChart(canvas, state, catalogs.Get(Language::English));

        Check(std::ranges::count_if(canvas.images, [](const auto &path) { return path.filename() == L"note.png"; }) >= 4,
              "The score draws its heads with the skin's note picture.");
        Check(std::ranges::all_of(canvas.turned, [](const auto &part) { return part.turns == 1; }),
              "Every long-note part turns a quarter to lie across the lane.");
        const auto bodies = parts(L"LNBody.png");
        const auto roll = std::ranges::find_if(bodies, [&](const auto &part) { return same(part.rect.x, x(0, .25F)); });
        Check(roll != bodies.end() && same(roll->rect.x + roll->rect.width, x(0, .5F)) && same(roll->rect.height, normal),
              "A roll's body runs from its head's centre to its end, as tall as its head.");
        Check(roll->color.red == taiko_note_look::ColorOf(key(TaikoNoteType::Roll)).red && roll->color.green == taiko_note_look::ColorOf(key(TaikoNoteType::Roll)).green,
              "A roll's body is drawn in the roll's colour.");
        Check(parts(L"LNBodyOverlay.png").size() == bodies.size(), "Each body has its overlay.");
        const auto tails = parts(L"LNTail.png");
        Check(std::ranges::any_of(tails, [&](const auto &part) {
                  return same(part.rect.x, x(0, .5F) - normal * .5F) && same(part.rect.width, normal);
              }), "A roll's tail starts half a head before its end.");
        Check(std::ranges::none_of(tails, [&](const auto &part) { return same(part.rect.x, x(3, .25F) - normal * .5F); }),
              "A balloon has a body and no tail.");
        const auto bigBodies = parts(L"BigLNBody.png");
        Check(bigBodies.size() == 1 && same(bigBodies.front().rect.height, big) && parts(L"BigLNTail.png").size() == 1,
              "A big roll draws the big body and tail at the big head's size.");
        const auto dots = parts(L"TickMarker.png");
        Check(dots.size() == 8 && same(dots.front().rect.width, normal * .5F),
              "A tick roll at 1/16 over half a measure has 8 ticks, half a head wide.");
        Check(parts(L"BuzzTickDiamond.png").size() == 4, "A buzz over a quarter measure has 4 diamond ticks.");

        // The parts scale with the heads at 50% and 300%.
        for (const int direction : {-1, 1})
        {
            for (int step = 0; step < 5; ++step)
                state.Mode().ZoomScoreView(state, direction, Point{editor_layout::SideWidth, editor_layout::BodyTop});
            canvas.turned.clear();
            state.Mode().DrawChart(canvas, state, catalogs.Get(Language::English));
            const float zoom = direction < 0 ? .5F : 3;
            const auto scaled = parts(L"LNBody.png");
            Check(!scaled.empty() && same(scaled.front().rect.height, normal * zoom), "The body scales with the zoom.");
        }

        // Realtime draws the same parts (at 25% the tick roll of measure 3 is in the area).
        state.ShowView(ComposeView::Realtime);
        Accept(state.SetRealtimeZoom(.25));
        canvas.turned.clear();
        state.Mode().DrawChart(canvas, state, catalogs.Get(Language::English));
        Check(!parts(L"LNBody.png").empty() && !parts(L"LNTail.png").empty() && !parts(L"TickMarker.png").empty(),
              "The realtime lane draws long notes with the same parts.");

        // A skin with its own note and no long-note pictures: those come from the Default Skin.
        const auto skinRoot = assets.UserAssetRoot() / "Skins" / "Score Skin";
        std::filesystem::create_directories(skinRoot / "Play");
        std::filesystem::copy_file(assets.Root() / "assets/skins/Default Skin/InGame/note.png", skinRoot / "Play/note.png",
                                   std::filesystem::copy_options::overwrite_existing);
        std::ofstream(skinRoot / "skin.ini") << "[Folders]\nInGame=Play\n[InGame]\nnote=note.png\n";
        canvas.skin.Initialize(L"Score Skin");
        state.ShowView(ComposeView::Score);
        canvas.turned.clear();
        canvas.images.clear();
        state.Mode().DrawChart(canvas, state, catalogs.Get(Language::English));
        const auto fallback = parts(L"LNBody.png");
        Check(!fallback.empty() && fallback.front().path.generic_wstring().find(L"Default Skin") != std::wstring::npos,
              "A skin without the long-note pictures draws the Default Skin's.");
        Check(std::ranges::any_of(canvas.images, [](const auto &path) {
                  return path.generic_wstring().find(L"Score Skin") != std::wstring::npos;
              }), "The skin's own note picture draws the heads.");
        canvas.skin.Initialize(L"Default Skin");
        std::filesystem::remove_all(skinRoot);

        std::cout << "Score skin notes: heads, bodies, tails, ticks, big parts, zoom, Realtime and fallback skin passed."
                  << std::endl;
    }

    // Whether a picture is a note's head.
    [[nodiscard]] bool IsHeadPicture(const std::filesystem::path &path)
    {
        constexpr std::array Heads{L"note.png", L"bignote.png", L"Balloon.png", L"DengDeng.png"};
        return std::ranges::any_of(Heads, [&path](const auto *head) { return path.filename() == head; });
    }

    // Realtime shows a long note's end as play and the score do: its tail and no circle (a Kat buzz's end line has no
    // Action and used to show a Don), selected or not. The end can still be pressed.
    void TestRealtimeLongNoteEnds()
    {
        const auto key = [](TaikoNoteType type) { return static_cast<int>(type); };
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        const TestCatalogs catalogs{assets};
        struct Case
        {
            TaikoNoteType type;
            std::vector<std::string> extra;
            Rational end;
        };
        const std::array cases{Case{TaikoNoteType::Buzz, {"Action=Kat", "TickDivision=32"}, {1, 16}},
                               Case{TaikoNoteType::Buzz, {"Action=Kat", "TickDivision=32"}, {1, 2}},
                               Case{TaikoNoteType::Buzz, {}, {1, 4}},
                               Case{TaikoNoteType::Roll, {}, {1, 4}},
                               Case{TaikoNoteType::BigRoll, {}, {1, 4}},
                               Case{TaikoNoteType::TickRoll, {}, {1, 4}},
                               Case{TaikoNoteType::Balloon, {}, {1, 4}},
                               Case{TaikoNoteType::DengDeng, {}, {1, 4}}};
        const auto endX = [](const Rational &end) { return JudgeX + WholeNotePixels * static_cast<float>(end.Value()); };
        for (const auto &note : cases)
        {
            PatternDocument pattern;
            pattern.mode = "Taiko";
            pattern.baseBpm = 120;
            pattern.notes = {
                {.position = {0, {}}, .keyType = key(note.type), .actionType = 1, .extraData = note.extra, .sourceOrder = 0},
                {.position = {0, note.end}, .keyType = key(note.type), .actionType = 2, .sourceOrder = 1}};
            EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(pattern));
            state.ShowView(ComposeView::Realtime);
            Accept(state.SetRealtimeZoom(1));
            state.SelectTool(0);
            const auto draw = [&](RecordingCanvas &canvas) {
                state.Mode().DrawChart(canvas, state, catalogs.Get(Language::English));
            };
            RecordingCanvas drawn, selected, moved;
            draw(drawn);
            Check(std::ranges::count_if(drawn.images, IsHeadPicture) == 1, "A long note has one head and no circle at its end.");
            const float end = endX(note.end);
            // Pressing the end picks the long note; its gold ring stands at the head alone.
            Accept(state.Mode().EditScore(state, {end, LaneY}, false));
            Check(state.SelectedNoteIds().contains(0) && state.SelectedNoteIds().contains(1),
                  "Pressing a long note's end selects it, both ends.");
            draw(selected);
            const auto rings = std::ranges::count_if(selected.boxes, [](const auto &box) {
                const auto &[rect, color] = box;
                const bool gold = color.red == ui_colors::theme::Sun.red && color.blue == ui_colors::theme::Sun.blue;
                return gold && rect.width >= NormalHead;
            });
            Check(rings == 1, "A selected long note has one gold ring, at its head.");
            // A double-click on the end goes to the end's time; a right-click there deletes the long note.
            Accept(state.Mode().ActivateScore(state, {end, LaneY}));
            Check(std::abs(state.TimeMilliseconds() - 2000.0 * static_cast<double>(note.end.Value())) < .01,
                  "Double-clicking the end moves the cursor to it.");
            draw(moved);
            Accept(state.Mode().EditScore(state, {JudgeX, LaneY}, true));
            Check(state.Document().Notes().empty(), "Deleting at the end removes the long note.");
        }
    }

    // The head far left of the area: the body and the tail show, and no circle.
    void TestRealtimeTailWithoutHeadInView()
    {
        constexpr int Roll = static_cast<int>(TaikoNoteType::Roll);
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        const TestCatalogs catalogs{assets};
        PatternDocument distant;
        distant.mode = "Taiko";
        distant.baseBpm = 120;
        distant.notes = {{.position = {0, {}}, .keyType = Roll, .actionType = 1, .sourceOrder = 0},
                         {.position = {8, {}}, .keyType = Roll, .actionType = 2, .sourceOrder = 1}};
        EditorWorkspace distantState(skin, CreateEditorMode("Taiko"), MakeEditorPtr(distant));
        distantState.ShowView(ComposeView::Realtime);
        Accept(distantState.SetRealtimeZoom(1));
        Accept(distantState.Seek(16'000));
        RecordingCanvas tailOnly;
        distantState.Mode().DrawChart(tailOnly, distantState, catalogs.Get(Language::English));
        const auto parts = [&tailOnly](const std::wstring_view file) {
            return std::ranges::count_if(tailOnly.turned, [file](const auto &part) { return part.path.filename() == file; });
        };
        Check(std::ranges::none_of(tailOnly.images, IsHeadPicture) && parts(L"LNBody.png") == 1 && parts(L"LNTail.png") == 1,
              "With its head out of view a long note shows its body and tail alone.");
    }

    // An end whose start is missing: nothing else shows it, so it keeps its circle.
    void TestRealtimeEndWithoutStart()
    {
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        const TestCatalogs catalogs{assets};
        PatternDocument lone;
        lone.mode = "Taiko";
        lone.baseBpm = 120;
        lone.notes = {{.keyType = static_cast<int>(TaikoNoteType::Roll), .actionType = 2, .sourceOrder = 0}};
        EditorWorkspace loneState(skin, CreateEditorMode("Taiko"), MakeEditorPtr(lone));
        loneState.ShowView(ComposeView::Realtime);
        loneState.SelectTool(0);
        RecordingCanvas circle;
        loneState.Mode().DrawChart(circle, loneState, catalogs.Get(Language::English));
        Check(std::ranges::count_if(circle.images, IsHeadPicture) == 1, "An end without its start is still shown.");
        Accept(loneState.Mode().EditScore(loneState, {JudgeX, LaneY}, true));
        Check(loneState.Document().Notes().empty(), "An end without its start can be deleted.");
    }

    void TestDelayViewsAndSnapping()
    {
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 120;
        pattern.notes = {{{0, {3, 4}}, 1}, {{1, {1, 4}}, 2}};
        pattern.timing = {{{0, {3, 4}}, TimingDirectiveType::Bpm, 120},
                          {{1, {1, 4}}, TimingDirectiveType::DelayMilliseconds, -1500}};
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        const TestCatalogs catalogs{assets};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(pattern));
        state.ShowView(ComposeView::Score);
        state.SelectTool(0);
        RecordingCanvas overview;
        state.Mode().DrawChart(overview, state, catalogs.Get(Language::English));
        // Cut positions are washed red in the score and never snap.
        const auto red = std::ranges::count_if(overview.rectangleColors, [](const auto &color) {
            return color.red > .85F && color.green < .35F && std::abs(color.alpha - .4F) < .01F;
        });
        Check(red > 0 && std::ranges::find(overview.labels, L"1") != overview.labels.end() &&
              std::ranges::find(overview.labels, L"2") != overview.labels.end(),
              "The score must number its measures and mark the cut section without BPM captions.");
        Check(std::ranges::none_of(overview.labels, [](const auto &label) { return label.starts_with(L"BPM"); }),
              "The score must number its measures and mark the cut section without BPM captions.");
        // Beats keep uniform widths: the note at 1/4 of the second measure sits a quarter into it.
        Accept(state.Mode().EditScore(state, {ScoreLeft + MeasureWidth * 1.25F, ScoreY}, false));
        RecordingForm panel;
        state.Mode().ShowNotePanel(panel, state, catalogs.Get(Language::English));
        Check(panel.Shows(L"1/4"), "A note at the shortened measure start must select its unchanged source fraction.");
        RecordingCanvas selected;
        state.Mode().CancelInteraction();
        state.SelectNotes({});
        state.DeleteNote(state.Document().Pattern().notes.back().sourceOrder);
        state.Mode().DrawChart(selected, state, catalogs.Get(Language::English));
        Accept(state.Mode().EditScore(state, {ScoreLeft + MeasureWidth, ScoreY}, false));
        Check(state.TimeMilliseconds() == 1000,
              "Overview snapping must use the visible delayed grid rather than the original uniform source spacing.");
        state.ShowView(ComposeView::Realtime);
        EffectDocument effects;
        effects.commands.push_back(
            {.position = {0, {}}, .kind = MakeEffectKind(EffectCommandType::MeasureLineVisible), .endValue = 1});
        Accept(state.Replace(state.Document().Pattern(), effects));
        RecordingCanvas realtime;
        state.Mode().DrawChart(realtime, state, catalogs.Get(Language::English));
        Check(std::ranges::any_of(realtime.rectangles, [](const auto &rect)
                                  { return std::abs(rect.x + rect.width * .5F - JudgeX) < .01F && rect.y == NotesTop &&
                                           rect.width == 5; }),
              "Realtime must draw the clipped measure start at the judgement line.");
        state.SelectTool(1);
        Accept(state.Mode().EditScore(state, {JudgeX, LaneY}, false));
        Check(std::ranges::any_of(state.Document().Pattern().notes, [](const auto &note) {
                  return note.position == MusicalPosition{1, {1, 4}};
              }) && state.TimeMilliseconds() == 1000,
              "Realtime and overview must select the same surviving beat at the clipped bar boundary.");
    }

    // Compose panels: timing kinds with Add/Apply, toggles with Exclude and Audio FX buses,
    // all as single history steps on the document.
    // Writing the form at a place takes the place of the same effect there, also of one a file made, and of no other.
    void TestFormReplacesTheSameEffect()
    {
        const auto parsed = ChartParser{}.ParseEffect("[Speed]\n1,0/1,#ScrollSpeed,Value=1\n"
                                                      "1,0/1,#NoteSpeed,Value=1\n"
                                                      "[Sounds]\n1,0/1,#Volume HitSound,Value=1\n"
                                                      "1,0/1,#Volume TickSound,Value=1\n"
                                                      "1,0/1,#LowPassCutoff HitSound,Value=1000\n",
                                                      "same-place.yme");
        Check(parsed.Succeeded(), "The same-place fixture must load.");
        const auto &source = parsed.document;
        for (std::size_t row = 0; row < source.commands.size(); ++row)
        {
            EditorEffectForm form;
            Check(!form.Load(source, row), "An editable effect row must load.");
            form.beginValue = form.endValue = "2";
            const auto written = form.Apply(source);
            Check(std::holds_alternative<EffectDocument>(written), "The form must be written.");
            const auto &effects = std::get<EffectDocument>(written);
            Check(effects.commands.size() == source.commands.size(),
                  "An effect written over the same one must replace it.");
            for (const auto &before : source.commands)
            {
                const auto after = std::ranges::find_if(effects.commands, [&before](const auto &command) {
                    return command.Type() == before.Type() && EffectTarget(command) == EffectTarget(before);
                });
                Check(after != effects.commands.end(), "No other effect may go.");
                const bool edited = &before == &source.commands[row];
                Check(after->beginValue == (edited ? 2 : before.beginValue), "Only the edited effect may change.");
            }
        }
    }

    void TestComposePanelEdits()
    {
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 120;
        pattern.timing = {{{0, {}}, TimingDirectiveType::Bpm, 120}};
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(pattern));
        state.OpenPanel(EditorPanel::Timing);
        Check(state.Focus() == EditorFocus::Timing && state.Tab() == EditorTab::Compose,
              "The Timing panel must own the timing list.");
        state.EditTimingForm([&](auto &draft) { draft.kind = EditorTimingKind::Delay; });
        state.EditTimingForm([&](auto &draft) { draft.measure = "3"; });
        state.EditTimingForm([&](auto &draft) { draft.fraction = "0/1"; });
        state.EditTimingForm([&](auto &draft) { draft.delay = "-250"; });
        Accept(state.AddTiming());
        const auto delayRow = [&state]() -> std::optional<std::size_t> {
            const auto &timing = state.Document().Timing();
            for (std::size_t i = 0; i < timing.size(); ++i)
                if (timing[i].type == TimingDirectiveType::DelayMilliseconds)
                    return i;
            return std::nullopt;
        };
        Check(delayRow() && state.Document().Timing()[*delayRow()].value == -250,
              "Add must write a delay at the form's position.");
        const auto revision = state.Document().Revision();
        Accept(state.SelectListRow(*delayRow(), false, false));
        Check(state.ListAnchor() == delayRow(), "The clicked row is the anchor the form edits.");
        state.EditTimingForm([&](auto &draft) { draft.fraction = "1/4"; });
        state.EditTimingForm([&](auto &draft) { draft.delay = "125"; });
        Accept(state.ApplyTimingRow());
        Check(state.Document().Timing().size() == 2 && state.Document().Timing()[*delayRow()].value == 125 &&
                  state.Document().Timing()[*delayRow()].position == MusicalPosition{2, {1, 4}},
              "Apply must move and change the selected row instead of adding another.");
        state.Undo();
        Check(state.Document().Revision() != revision && state.Document().Timing()[*delayRow()].value == -250,
              "Apply must undo in one step.");
        state.EditTimingForm([&](auto &draft) { draft.kind = EditorTimingKind::Bpm; });
        state.EditTimingForm([&](auto &draft) { draft.measure = "2"; });
        state.EditTimingForm([&](auto &draft) { draft.fraction = "0/1"; });
        state.EditTimingForm([&](auto &draft) { draft.bpm = "180"; });
        Accept(state.AddTiming());
        Check(state.Document().Timing().size() == 3, "Add must keep the other timing kinds.");

        state.OpenPanel(EditorPanel::Zones);
        const auto &form = state.EffectForm();
        state.EditEffectForm([&](auto &draft) { draft.selection = EffectCommandType::Highlight; });
        state.EditEffectForm([&](auto &draft) { draft.startMeasure = "2"; });
        state.EditEffectForm([&](auto &draft) { draft.startFraction = "0/1"; });
        state.EditEffectForm([&](auto &draft) { draft.beginValue = draft.endValue = "1"; });
        Accept(state.ApplyEffect());
        state.EditEffectForm([&](auto &draft) { draft.selection = EffectCommandType::SyncopationZone; });
        state.EditEffectForm([&](auto &draft) { draft.excluded = "1|2"; });
        Accept(state.ApplyEffect());
        const auto written = ChartEditor::WriteEffects(state.Document().Effects());
        Check(written.find("#Highlight ON") != std::string::npos &&
                  written.find("#Syncopation ON, Exclude=1|2") != std::string::npos,
              "Zone toggles must write ON states and the Exclude divisors.");
        state.EditEffectForm([&](auto &draft) { draft.excluded = "0"; });
        const bool rejected = state.ApplyEffect().has_value();
        Check(rejected, "Exclude divisors outside 1..1024 must be rejected.");

        state.OpenPanel(EditorPanel::AudioEffects);
        state.EditEffectForm([&](auto &draft) { draft.selection = EffectCommandType::LowPassCutoff; });
        state.EditEffectForm([&](auto &draft) { draft.audioBus = "Music"; });
        state.EditEffectForm([&](auto &draft) { draft.startMeasure = "2"; });
        state.EditEffectForm([&](auto &draft) { draft.startFraction = "0/1"; });
        state.EditEffectForm([&](auto &draft) { draft.endMeasure = "3"; });
        state.EditEffectForm([&](auto &draft) { draft.endFraction = "0/1"; });
        state.EditEffectForm([&](auto &draft) { draft.beginValue = "800"; });
        state.EditEffectForm([&](auto &draft) { draft.endValue = "20000"; });
        state.EditEffectForm([&](auto &draft) { draft.curve = AutomationCurve::Exponential; });
        state.EditEffectForm([&](auto &draft) { draft.excluded.clear(); });
        Accept(state.ApplyEffect());
        const auto &commands = state.Document().Effects().commands;
        const auto lowPass = std::ranges::find(commands, EffectCommandType::LowPassCutoff, &EffectCommand::Type);
        Check(lowPass != commands.end() && EffectTarget(*lowPass) == "Music" && lowPass->endPosition.has_value(),
              "Audio FX must keep its bus and Area.");
        const auto row = static_cast<std::size_t>(lowPass - commands.begin());
        Accept(state.SelectListRow(row, false, false));
        state.EditEffectForm([&](auto &draft) {
            Check(!draft.Load(state.Document().Effects(), row), "The row loads.");
        });
        Check(form.audioBus == "Music" && form.endMeasure == "3", "Loading an Audio FX row must restore bus and Area.");
        state.EditEffectForm([&](auto &draft) { draft.beginValue = "1200"; });
        Accept(state.ApplyEffectRow());
        Check(std::ranges::count(state.Document().Effects().commands, EffectCommandType::LowPassCutoff,
                                 &EffectCommand::Type) == 1,
              "Apply must replace the selected Audio FX row.");
        TestFormReplacesTheSameEffect();
    }

    // Apply on a timing row: without a change it writes the same number, however many digits it has; a refused measure
    // length leaves the row it was to replace; an accepted one takes its place as one edit.
    void TestTimingRowApply()
    {
        constexpr double Bpm = 184.615384615, Delay = -12.3456789012;
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 120;
        pattern.notes = {{{4, {}}, 1}};
        pattern.timing = {{{1, {}}, TimingDirectiveType::Bpm, Bpm}, {{2, {}}, TimingDirectiveType::DelayMilliseconds, Delay}};
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(pattern));
        state.OpenPanel(EditorPanel::Timing);
        const auto choose = [&state](const std::size_t row) {
            Accept(state.SelectListRow(row, false, false));
            const auto &directive = state.Document().Timing()[row];
            state.EditTimingForm([&directive](auto &draft) {
                draft.kind = TimingKindOf(directive.type);
                draft.measure = std::to_string(directive.position.measure + 1);
                draft.fraction = Fraction(directive.position.fraction);
                TimingKind(draft.kind).Load(draft, directive);
            });
        };
        for (std::size_t row = 0; row < 2; ++row)
        {
            const double value = state.Document().Timing()[row].value;
            choose(row);
            Accept(state.ApplyTimingRow());
            Check(state.Document().Timing().size() == 2 && state.Document().Timing()[row].value == value,
                  "Apply without a change keeps the exact BPM and delay.");
        }
        Check(state.TimingForm().delay == "-12.3456789012", "The form shows every digit of the value.");

        for (const char *const refusedLength : {"abc", "", "0/4", "-1/4"})
        {
            choose(0);
            const auto revision = state.Document().Revision();
            const auto undoes = state.Document().CanRedo();
            state.EditTimingForm([refusedLength](auto &draft) {
                draft.kind = EditorTimingKind::MeasureLength;
                draft.measureLength = refusedLength;
            });
            Check(state.ApplyTimingRow().has_value(), "A measure length that is none is refused.");
            Check(state.Document().Revision() == revision && state.Document().CanRedo() == undoes,
                  "A refused measure length leaves the history as it was.");
            Check(state.Document().Timing().size() == 2 && state.Document().Timing()[0].value == Bpm,
                  "A refused measure length leaves the row.");
        }
        choose(0);
        state.EditTimingForm([](auto &draft) {
            draft.kind = EditorTimingKind::MeasureLength;
            draft.measureLength = "3/4";
        });
        Accept(state.ApplyTimingRow());
        Check(state.Document().Timing().size() == 2 &&
                  std::ranges::none_of(state.Document().Timing(), [](const auto &directive) {
                      return directive.type == TimingDirectiveType::Bpm;
                  }) && state.Document().Timeline().MeasureLength(1) == Rational{3, 4},
              "A measure length takes the place of the BPM row.");
        state.Undo();
        Check(state.Document().Timing().size() == 2 && state.Document().Timing()[0].value == Bpm &&
                  state.Document().Timeline().MeasureLength(1) == Rational{1},
              "One Undo brings the row back.");
    }

    // A tempo or measure length that would put the cursor past the 100,000th measure is refused with the status line's
    // reason. Undo, Redo and a chart written elsewhere can still put it there: the editor then stays in the last measure
    // and goes on.
    void TestTempoKeepsCursorInMeasures()
    {
        const EditorMessage beyond = EditorMessage::Keyed(EditorTimeBeyondMeasures);
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 120;
        pattern.notes = {{{0, {}}, 1}};
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        const TestCatalogs catalogs{assets};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(pattern));
        const auto draw = [&](EditorWorkspace &drawn) {
            for (const auto view : {ComposeView::Realtime, ComposeView::Score})
            {
                drawn.ShowView(view);
                RecordingCanvas canvas;
                drawn.Mode().DrawChart(canvas, drawn, catalogs.Get(Language::English));
            }
        };
        const auto bpm = [&state](const std::string &value) {
            state.EditTimingForm([&value](auto &draft) {
                draft.kind = EditorTimingKind::Bpm;
                draft.measure = "1";
                draft.fraction = "0/1";
                draft.bpm = value;
            });
            return state.AddTiming();
        };
        constexpr double ThreeMinutes = 180'000;
        Accept(state.Seek(ThreeMinutes));
        const auto revision = state.Document().Revision();
        Check(bpm("200000") == beyond, "A BPM that leaves the cursor without a measure is refused with the reason.");
        state.EditTimingForm([](auto &draft) {
            draft.kind = EditorTimingKind::MeasureLength;
            draft.measureLength = "1/2000";
        });
        Check(state.AddTiming() == beyond, "So is such a measure length.");
        auto fast = state.Document().Pattern();
        fast.baseBpm = 200'000;
        Check(state.Replace(fast, state.Document().Effects()) == beyond, "So is such a Base BPM.");
        Check(state.Document().Revision() == revision && !state.Document().CanUndo() &&
                  state.TimeMilliseconds() == ThreeMinutes,
              "A refused tempo changes nothing.");
        draw(state);
        // Just inside: measures of 1.8 ms put 100,000 of them at the cursor.
        Accept(bpm("130000"));
        draw(state);
        state.Undo();

        // Taken with the cursor at the start, undone, and redone with the cursor far on.
        Accept(state.Seek(0));
        Accept(bpm("200000"));
        state.Undo();
        Accept(state.Seek(ThreeMinutes));
        state.Redo();
        Check(state.TimeMilliseconds() == ThreeMinutes, "Redo keeps the cursor.");
        draw(state);
        const auto measure = MeasureNearTime(state.Document().Timeline(), state.TimeMilliseconds());
        Check(std::get<std::int64_t>(measure) == MaximumMeasureCount - 1, "The cursor is then in the last measure.");
        const auto place = state.CursorGridPosition();
        const auto *const position = std::get_if<MusicalPosition>(&place);
        Check(position != nullptr && position->measure == MaximumMeasureCount - 1 &&
                  position->fraction < state.Document().Timeline().MeasureLength(position->measure),
              "Its grid position is a step of that measure.");
        static_cast<void>(state.PrepareAudioPreview());
        // A chart already so can be edited, also back into reach.
        Accept(state.AddNote({1, {}}, 2));
        Accept(bpm("120"));
        draw(state);

        // A chart written elsewhere: the metronome's end (8 s without music) lies past its last measure.
        PatternDocument written = pattern;
        written.baseBpm = 1e7;
        EditorWorkspace opened(skin, CreateEditorMode("Taiko"), MakeEditorPtr(written));
        draw(opened);
        static_cast<void>(opened.PrepareAudioPreview());
        Accept(opened.AddNote({1, {}}, 2));
    }

    void TestInitialSelectionAndRealtimeGrid()
    {
        PatternDocument pattern;
        pattern.baseBpm = 120;
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        const TestCatalogs catalogs{assets};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(pattern));
        Check(state.Score().View() == ComposeView::Realtime, "Compose must open on the Realtime view.");
        // The score view seeks to a clicked beat; the realtime lane keeps the cursor.
        state.ShowView(ComposeView::Score);
        Accept(state.PlaceNote({0, {1, 4}}));
        Check(state.Document().Notes().empty() && !state.Mode().HasPendingPlacement() &&
                  state.TimeMilliseconds() == 500,
              "A new editor must select/seek without placing a note.");
        RecordingCanvas tools;
        state.Mode().DrawTools(tools, state, catalogs.Get(Language::English));
        const bool selectLit = std::ranges::any_of(std::views::iota(std::size_t{}, tools.rectangles.size()), [&](auto i) {
            const auto &rect = tools.rectangles[i];
            const auto &color = tools.rectangleColors[i];
            // The Select button in the tools' strip carries the gold bar at its left.
            const bool inToolColumn = rect.x == editor_layout::StageStripWidth;
            const bool litColor = color.red > .9F && color.blue < .3F;
            return inToolColumn && rect.width == 3 && litColor;
        });
        Check(selectLit && !tools.actions.empty(), "Selection must start active and display the cursor/eraser icon.");
        const auto drawsPicture = [&tools](const std::wstring_view name)
        {
            return std::ranges::any_of(tools.images, [name](const auto &path)
                                       { return path.filename() == name && std::filesystem::is_regular_file(path); });
        };
        Check(drawsPicture(L"ToolCursor.png"), "Selection must start active and display the cursor icon.");
        Check(drawsPicture(L"ToolMarquee.png") && drawsPicture(L"ToolDraw.png"),
              "The tools' two sides show the marquee and the pencil.");
        const std::array cases{
            std::pair{1, Color{1, 1, 1, 1}}, std::pair{2, Color{1, .2F, .2F, 1}},
            std::pair{4, Color{.2F, .5F, 1, 1}}, std::pair{8, Color{1, .9F, .1F, 1}},
            std::pair{16, Color{.65F, .65F, .65F, 1}}, std::pair{3, Color{.15F, 1, .3F, 1}},
            std::pair{6, Color{.8F, .35F, 1, 1}}, std::pair{5, Color{1, .55F, .1F, 1}}};
        state.ShowView(ComposeView::Realtime);
        Accept(state.Seek(0));
        // The cases name quarter-note divisions; the Beat division counts whole-note steps (d quarters = 4d steps).
        for (const auto &[division, expected] : cases)
        {
            Accept(state.SetDivision(division * 4));
            RecordingCanvas grid;
            grid.deviceScale = .5F;
            state.Mode().DrawChart(grid, state, catalogs.Get(Language::English));
            // Default spacing is 50%.
            const float tickX = JudgeX + WholeNotePixels * .5F / static_cast<float>(division * 4);
            bool foundTick = false, foundBar = false;
            for (std::size_t i = 0; i < grid.rectangles.size(); ++i)
            {
                const auto &rect = grid.rectangles[i];
                const float center = rect.x + rect.width * .5F;
                // A bar line runs from the lane's top to the waveform.
                if (rect.y == NotesTop && rect.height == NotesHeight)
                    foundBar |= std::abs(center - JudgeX) < .01F && rect.width * grid.deviceScale >= 5;
                if (std::abs(rect.y - (NotesTop + NotesHeight * .18F)) >= .01F || std::abs(center - tickX) >= .02F)
                    continue;
                if (std::abs(rect.width * grid.deviceScale - 2) >= .01F) continue;
                const auto &color = grid.rectangleColors[i];
                const bool rgbMatches = std::abs(color.red - expected.red) < .001F &&
                                        std::abs(color.green - expected.green) < .001F &&
                                        std::abs(color.blue - expected.blue) < .001F;
                foundTick = rgbMatches && std::abs(color.alpha - .55F) < .001F;
            }
            Check(foundTick && foundBar, "Realtime grid must use the requested colors and device-pixel widths.");
        }
    }

    // The Beat grid counts whole-note steps and starts again at each measure line: a step is the note value at the
    // tempo in force, a measure that is not whole steps ends with a shorter step, and the cursor's grid position (what
    // the position caption shows) changes at every wheel step with a small reduced fraction. A 7/10 measure at 180 BPM
    // and a BPM change inside the next measure, at 1/4, 1/3 and 1/16, forward and back. The chart is not edited.
    void TestBeatGridFollowsMeasures()
    {
        PatternDocument pattern;
        pattern.baseBpm = 120;
        pattern.timing = {{{0, {}}, TimingDirectiveType::Bpm, 120},
                          {{1, {}}, TimingDirectiveType::MeasureLength, 0, {7, 10}},
                          {{1, {}}, TimingDirectiveType::Bpm, 180},
                          {{2, {}}, TimingDirectiveType::MeasureLength, 0, {1, 1}},
                          {{2, {3, 8}}, TimingDirectiveType::Bpm, 90}};
        pattern.notes = {{{0, {1, 4}}, 1}, {{1, {1, 2}}, 2}, {{2, {3, 8}}, 1}};
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(pattern));
        state.ShowView(ComposeView::Realtime);
        const auto revision = state.Document().Revision();
        const auto &timeline = state.Document().Timeline();
        const auto milliseconds = [&](const MusicalPosition &at) { return timeline.Compile(at).count() / 1000.0; };
        for (const int division : {4, 3, 16})
        {
            Accept(state.SetDivision(division));
            Accept(state.Seek(0));
            // Each measure's steps from its own line, then the line after the third measure.
            std::vector<MusicalPosition> grid;
            for (std::int64_t m = 0; m < 3; ++m)
                for (std::int64_t k = 0; Rational{k, division} < timeline.MeasureLength(m); ++k)
                    grid.push_back({m, {k, division}});
            grid.push_back({3, {}});
            for (std::size_t i = 0; i + 1 < grid.size(); ++i)
            {
                Check(std::get<MusicalPosition>(state.CursorGridPosition()) == grid[i] &&
                          grid[i].fraction.Denominator() <= division,
                      "The cursor's grid position is the measure's step, a reduced fraction of the division.");
                const double before = state.TimeMilliseconds();
                Accept(state.Mode().ScrollScore(state, 1));
                Check(std::get<MusicalPosition>(state.CursorGridPosition()) == grid[i + 1],
                      "One wheel step moves to the next grid position.");
                Check(std::abs(state.TimeMilliseconds() - before - (milliseconds(grid[i + 1]) - milliseconds(grid[i]))) <
                          .002,
                      "One wheel step lasts the grid step at the tempo in force.");
            }
            for (std::size_t i = grid.size() - 1; i > 0; --i)
            {
                Accept(state.Mode().ScrollScore(state, -1));
                Check(std::get<MusicalPosition>(state.CursorGridPosition()) == grid[i - 1],
                      "A wheel step back returns to the previous position.");
            }
        }
        // The note values themselves (a whole note is 240,000 / BPM ms) at 1/4.
        Accept(state.SetDivision(4));
        const auto step = [&](const MusicalPosition from) {
            Accept(state.Seek(milliseconds(from)));
            Accept(state.Mode().ScrollScore(state, 1));
            return state.TimeMilliseconds() - milliseconds(from);
        };
        Check(std::abs(step({0, {}}) - 500) < .002, "At 120 BPM a 1/4 step is a quarter note, 500 ms.");
        Check(std::abs(step({1, {}}) - 1000.0 / 3) < .002, "At 180 BPM a 1/4 step is a quarter note, 333 ms.");
        Check(std::abs(step({1, {1, 2}}) - 800.0 / 3) < .002 &&
                  std::get<MusicalPosition>(state.CursorGridPosition()) == MusicalPosition{2, {}},
              "The 7/10 measure ends with a 1/5 step (267 ms at 180 BPM) on the next measure's line.");
        Check(std::abs(step({2, {1, 4}}) - 500) < .002,
              "A step across the BPM change at 3/8 is 1/8 at 180 BPM and 1/8 at 90 BPM, 500 ms.");
        Check(std::abs(step({2, {1, 2}}) - 2000.0 / 3) < .002, "At 90 BPM a 1/4 step is a quarter note, 667 ms.");
        Check(state.Document().Revision() == revision, "Moving on the grid does not edit the chart.");
    }

    void TestRealtimeZoomAndTransport()
    {
        for (const double zoom : {.25, .5, 1., 2., 4.})
        {
            PatternDocument pattern;
            pattern.baseBpm = 120;
            const BuiltInAssets assets = InstallTestAssets();
            SkinSetSelection skin{assets};
            const TestCatalogs catalogs{assets};
            EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(pattern));
            state.SelectTool(1);
            state.ShowView(ComposeView::Realtime);
            Accept(state.SetRealtimeZoom(zoom));
            RecordingCanvas empty;
            state.Mode().DrawChart(empty, state, catalogs.Get(Language::English));
            Check(std::ranges::any_of(
                      empty.rectangles,
                      [](const auto &rect)
                      {
                          const bool origin = rect.x == Places.centre.x && rect.y == LaneTop;
                          return origin && rect.width == Places.centre.width && rect.height == LaneHeight;
                      }),
                  "Spacing must not resize the realtime lane.");
            // An eighth note stays inside the lane even at 400%.
            const float x = JudgeX + WholeNotePixels / 8 * static_cast<float>(zoom);
            Accept(state.Mode().EditScore(state, {x, LaneY}, false));
            Check(state.Document().Notes().size() == 1 &&
                      state.Document().Notes().front().note.position.fraction == Rational{1, 8},
                  "Realtime snapping must use the same zoomed time coordinates as drawing.");
            RecordingCanvas notes;
            state.Mode().DrawChart(notes, state, catalogs.Get(Language::English));
            Check(std::ranges::any_of(notes.imageRectangles, [&](const auto &rect) {
                      return std::abs(rect.x + NormalHead * .5F - x) < .1F && std::abs(rect.width - NormalHead) < .01F;
                  }),
                  "Spacing must scale note distance without scaling the skin's head.");
            const auto revision = state.Document().Revision();
            Accept(state.SetRealtimeZoom(1));
            Check(state.Document().Revision() == revision && state.Document().Notes().front().timing.count() == 250'000,
                  "Spacing must not edit source beats or compiled note times.");
            Accept(state.SeekFirstNote());
            Check(state.TimeMilliseconds() == 250, "First Z must seek to the first note.");
            Accept(state.SeekFirstNote());
            Check(state.TimeMilliseconds() == 0, "Second Z must seek to zero.");
            Accept(state.SeekFirstNote());
            Check(state.TimeMilliseconds() == 250, "Subsequent Z must return to the first note.");
            Accept(state.Seek(100));
            Accept(state.SeekFirstNote());
            Check(state.TimeMilliseconds() == 250, "A manual seek must reset the consecutive-Z toggle.");
            Accept(state.Seek(0));
            Accept(state.Mode().ScrollScore(state, 1));
            Check(state.TimeMilliseconds() == 125,
                  "Realtime wheel must advance one selected sixteenth-note grid step.");
            Accept(state.Mode().ScrollScore(state, -1));
            Accept(state.Mode().ScrollScore(state, -1));
            Check(state.TimeMilliseconds() == 0 && state.Document().Revision() == revision,
                  "Realtime wheel must clamp at the chart start and preserve the score.");
            state.ShowView(ComposeView::Score);
            Check(state.Score().View() == ComposeView::Score, "The score view must be selected for the wheel check.");
            Accept(state.Mode().ScrollScore(state, 1));
            Check(state.TimeMilliseconds() == 125,
                  "Score wheel must advance the same one-division grid step as the realtime view, not one measure.");
            Accept(state.Mode().ScrollScore(state, -1));
            Check(state.TimeMilliseconds() == 0, "Score wheel must step back by the same grid division.");
            state.ShowView(ComposeView::Realtime);
            const bool rejected = state.SetRealtimeZoom(std::numeric_limits<double>::infinity()).has_value();
            Check(rejected && state.Score().realtimeZoom == 1, "Invalid zoom must preserve the current scale.");
        }
    }

    void TestSelectionClipboardAndHistory()
    {
        PatternDocument source;
        source.baseBpm = 120;
        source.notes = {{{0, {}}, 1}, {{0, {1, 4}}, 2}, {{1, {}}, 2}, {{1, {1, 8}}, 1}, {{1, {1, 4}}, 1}};
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        const TestCatalogs catalogs{assets};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(source));
        state.ShowView(ComposeView::Score);
        state.SelectTool(0);
        RecordingCanvas canvas;
        state.Mode().DrawChart(canvas, state, catalogs.Get(Language::English));
        Check(state.Mode().BeginScoreSelection(state, {ScoreLeft, ScoreY}), "Q must enable beat-range dragging.");
        Check(state.Mode().UpdateScoreSelection(state, {ScoreLeft + MeasureWidth * .25F, ScoreY}, true),
              "Dragging must complete on release.");
        Check(state.SelectedNoteIds().size() == 2 &&
                  state.NoteSelectionRange()->second.fraction == Rational{1, 4},
              "Drag selection must preserve its exact beat interval.");
        Accept(state.CopySelection());
        Accept(state.Seek(2000));
        const auto before = ChartEditor::WritePattern(state.Document().Pattern());
        Accept(state.PasteSelection(false));
        const auto pasted = ChartEditor::WritePattern(state.Document().Pattern());
        const auto &notes = state.Document().Notes();
        Check(notes.size() == 5 &&
                  std::ranges::any_of(
                      notes, [](const auto &n)
                      { return n.note.position == MusicalPosition{1, {1, 8}} && n.note.keyType == 1; }),
              "Paste without blanks must preserve an unrelated note in the copied gap.");
        Check(std::ranges::any_of(notes, [](const auto &n)
                                  { return n.note.position == MusicalPosition{1, {}} && n.note.keyType == 1; }),
              "Paste must overwrite a destination Kat with the copied Don.");
        state.Undo();
        Check(ChartEditor::WritePattern(state.Document().Pattern()) == before,
              "One Undo must restore every overwritten note, including the original Kat.");
        state.Redo();
        Check(ChartEditor::WritePattern(state.Document().Pattern()) == pasted,
              "One Redo restores the whole paste.");
        state.Undo();
        Accept(state.PasteSelection(true));
        Check(state.Document().Notes().size() == 4 &&
                  std::ranges::none_of(state.Document().Notes(), [](const auto &n)
                                       { return n.note.position == MusicalPosition{1, {1, 8}}; }),
              "Paste with blanks must remove the destination gap's old note.");
        state.Undo();
        Check(ChartEditor::WritePattern(state.Document().Pattern()) == before,
              "Undo of paste-with-blanks must restore gap contents and replaced notes together.");

        // A copied selection retains blank margins even when it contains no note.
        state.SelectNoteRange({2, {}}, {2, {1, 4}});
        Accept(state.CopySelection());
        Accept(state.Seek(2000));
        Accept(state.PasteSelection(true));
        Check(state.Document().Notes().size() == 2,
              "An entirely blank copied interval must erase the destination interval.");
        state.Undo();
        Check(ChartEditor::WritePattern(state.Document().Pattern()) == before,
              "Blank paste must be fully reversible.");

        state.OpenPanel(EditorPanel::Timing);
        state.EditTimingForm([&](auto &draft) { draft.measure = "1"; });
        state.EditTimingForm([&](auto &draft) { draft.fraction = "0/1"; });
        state.EditTimingForm([&](auto &draft) { draft.bpm = "180"; });
        Accept(state.ApplyBpm());
        state.EditTimingForm([&](auto &draft) { draft.fraction = "1/4"; });
        state.EditTimingForm([&](auto &draft) { draft.bpm = "240"; });
        Accept(state.ApplyBpm());
        Accept(state.SelectListRow(0, false, false));
        Accept(state.SelectListRow(1, false, true));
        Check(state.IsListRowSelected(0) && state.IsListRowSelected(1), "Shift-click selects a timing range.");
        Accept(state.CopySelection());
        Accept(state.Seek(state.Document().Timeline().Compile({1, {}}).count() / 1000.0));
        Accept(state.PasteSelection(false));
        Check(state.Document().Timing().size() == 4, "Timing multi-paste must keep both copied BPM changes.");
        state.Undo();
        Check(state.Document().Timing().size() == 2, "Timing multi-paste is one undo action.");

        EffectDocument effects;
        EffectCommand point;
        point.kind = MakeEffectKind(EffectCommandType::NoteSpeed);
        point.beginValue = point.endValue = 2;
        effects.commands.push_back(point);
        point.kind = MakeEffectKind(EffectCommandType::BusVolume);
        SetEffectBus(point.kind, "HitSound");
        point.beginValue = point.endValue = .6;
        point.position = {0, {1, 4}};
        effects.commands.push_back(point);
        Accept(state.Replace(state.Document().Pattern(), effects));
        state.OpenPanel(EditorPanel::Volume);
        Accept(state.SelectListRow(0, false, false));
        Accept(state.SelectListRow(1, true, false));
        Accept(state.CopySelection());
        Accept(state.PasteSelection(false));
        Check(state.Document().Effects().commands.size() == 4, "Ctrl-clicked effect rows must paste as a group.");
        state.Undo();
        Check(state.Document().Effects().commands.size() == 2, "Effect multi-paste must undo as a group.");
        auto metadata = state.Document().Pattern();
        metadata.name = "Changed";
        metadata.romanizedName = "Changed (romanized)";
        metadata.makers = {PatternMaker{"Maker", "Maker (romanized)"}};
        Accept(state.Replace(metadata, state.Document().Effects()));
        state.Undo();
        Check(state.Document().Pattern().name.empty() && state.Document().Pattern().romanizedName.empty() &&
                  state.Document().Pattern().makers.empty(),
              "Metadata edits must participate in the same history.");
        state.Redo();
        Check(state.Document().Pattern().name == "Changed", "Metadata redo must restore its value.");
        Check(state.Document().Pattern().romanizedName == "Changed (romanized)" &&
                  state.Document().Pattern().makers == metadata.makers,
              "Metadata redo must restore the romanized lines too.");
    }

    void TestLastNoteSeeking()
    {
        PatternDocument pattern;
        pattern.baseBpm = 120;
        pattern.notes = {{{0, {1, 8}}, 1, 0}, {{0, {1, 4}}, 11, 1}, {{1, {1, 2}}, 11, 2}};
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(pattern));
        const auto revision = state.Document().Revision();
        Accept(state.SeekLastNote());
        Check(state.TimeMilliseconds() == 3000, "First X must include the last long-note tail.");
        Accept(state.SeekLastNote());
        Check(state.TimeMilliseconds() == 4000,
              "Without music the second X goes to the measure after the last note's.");
        Accept(state.SeekFirstNote());
        Check(state.TimeMilliseconds() == 250, "Z must reset X and seek the first note.");
        Accept(state.SeekLastNote());
        Check(state.TimeMilliseconds() == 3000, "Changing from Z to X must restart at the last note.");
        Accept(state.SeekFirstNote());
        Check(state.TimeMilliseconds() == 250, "Changing from X to Z must restart at the first note.");
        Accept(state.Seek(100));
        Accept(state.SeekLastNote());
        Check(state.TimeMilliseconds() == 3000 && state.Document().Revision() == revision,
              "Manual seeking must reset X without editing the score.");
        EditorWorkspace empty(skin, CreateEditorMode("Taiko"),
                              MakeEditorPtr(PatternDocument{}));
        Accept(empty.SeekLastNote());
        Check(empty.TimeMilliseconds() == 0, "An empty chart must have a zero last-note destination.");
    }

    void TestPreviewMatchesPlay()
    {

        const auto parsed = ChartParser{}.ParsePattern("Version: 1\nBase BPM: 180\nMode: Taiko\n[Pattern]\n"
                                                              "0/1,17,1,,Action = Kat,TickDivision = 64\n1/2,17,2\n");
        Check(parsed.Succeeded(), "Spaced Buzz regression chart failed to parse.");
        auto document = MakeEditor(parsed.document);
        auto editorMode = CreateEditorMode("Taiko");
        const auto markers = editorMode->AudioMarkers(document).markers;
        auto play = TaikoMode{}.CreateSession(document.Pattern());
        Check(play.Succeeded(), "Spaced options failed to load in play.");
        const auto hit = play.session->ProcessInput('D', InputEdge::Pressed, {});
        const auto *presentation = play.session->FindNotePresentation(1);
        Check(markers.size() == 33 && markers.size() == presentation->tickTimes.size() + 1 &&
                  markers.front().sound == hit.audioCues.front().sound,
              "Editor/play must share spaced/case-insensitive Action and TickDivision interpretation.");
        for (std::size_t i = 1; i < markers.size(); ++i)
            Check(markers[i].seconds == presentation->tickTimes[i - 1].count() / 1e6 &&
                      markers[i].sound == KatHit,
                  "Preview Buzz ticks diverged from play times/action.");
        auto purple = PatternDocument{};
        purple.mode = "Taiko";
        purple.notes.push_back({{0, {}}, 5, 0});
        auto purpleDocument = MakeEditor(purple);
        const auto purpleMarkers = editorMode->AudioMarkers(purpleDocument).markers;
        auto purplePlay = TaikoMode{}.CreateSession(purple);
        Check(purplePlay.Succeeded(), "Explicit Taiko Purple fixture failed to load.");
        const auto don = purplePlay.session->ProcessInput('C', InputEdge::Pressed, {});
        const auto kat = purplePlay.session->ProcessInput('D', InputEdge::Pressed, {});
        Check(purpleMarkers.size() == 2 && purpleMarkers[0].sound == don.audioCues.front().sound &&
                  purpleMarkers[1].sound == kat.audioCues.front().sound,
              "Purple preview must include both play sounds.");

        // Explicit table assignments beat timed defaults; timed overrides are
        // resolved independently for the two Purple input sounds.
        EffectDocument effects;
        effects.hitSounds = {{"own", "own.wav"}, {"don", "don.wav"}, {"kat", "kat.wav"}};
        effects.hitSoundChanges = {{{0, {}}, "don", 1}, {{0, {}}, "kat", 2}};
        Accept(purpleDocument.Replace(purple, effects));
        const auto changed = editorMode->AudioMarkers(purpleDocument).markers;
        auto changedPlay = TaikoMode{}.CreateSession(purple, effects);
        Check(changedPlay.Succeeded(), "Explicit Taiko sound override fixture failed to load.");
        const auto changedDon = changedPlay.session->ProcessInput('C', InputEdge::Pressed, {});
        const auto changedKat = changedPlay.session->ProcessInput('D', InputEdge::Pressed, {});
        Check(changed[0].sound == changedDon.audioCues.front().sound &&
                  changed[1].sound == changedKat.audioCues.front().sound,
              "Timed sound overrides diverged between preview/play.");
        purple.notes.front().hitSound = "own";
        Accept(purpleDocument.Replace(purple, effects));
        const auto assigned = editorMode->AudioMarkers(purpleDocument).markers;
        Check(assigned[0].sound == "Chart.HitSound.own" && assigned[1].sound == assigned[0].sound,
              "Explicit hit sound must override both default Purple sounds.");

        // Timed overrides by compiled time, as play builds them (CompileHitSoundChanges): of two changes at one time
        // the later in the document wins, a Kat change leaves Don alone, and an edit moves what plays.
        PatternDocument dons;
        dons.mode = "Taiko";
        for (std::int64_t measure = 0; measure < 5; ++measure)
            dons.notes.push_back({{measure, {}}, 1, 0});
        EffectDocument timedSounds;
        timedSounds.hitSounds = {{"a", "a.wav"}, {"b", "b.wav"}, {"c", "c.wav"}, {"k", "k.wav"}};
        timedSounds.hitSoundChanges = {{{1, {}}, "a", 1}, {{1, {}}, "b", 1}, {{2, {}}, "k", 2}, {{3, {}}, "c", 1}};
        auto donDocument = MakeEditor(dons, timedSounds);
        const auto sounds = [&] {
            std::vector<std::string> played;
            for (const auto &marker : editorMode->AudioMarkers(donDocument).markers)
                played.push_back(marker.sound);
            return played;
        };
        const auto own = [](const char *index) { return "Chart.HitSound." + std::string(index); };
        Check(sounds() == std::vector<std::string>{DonHit, own("b"), own("b"), own("c"), own("c")},
              "Each Don plays the last Don change by its time; the later of two at one time.");
        timedSounds.hitSoundChanges.back().position = {4, {}};
        Accept(donDocument.Replace(dons, timedSounds));
        Check(sounds() == std::vector<std::string>{DonHit, own("b"), own("b"), own("b"), own("c")},
              "A moved change plays from its new time.");

        auto invalid = parsed.document;
        invalid.notes.front().extraData = {"Action = Kat", "TickDivision = 1025"};
        Accept(document.Replace(invalid, {}));
        const auto rejected = editorMode->AudioMarkers(document);
        Check(rejected.error && rejected.markers.empty() && !TaikoMode{}.CreateSession(invalid).Succeeded(),
              "Editor/play must reject the same out-of-range TickDivision.");
    }

    // A Volume curve that fails only at u = 0.1 (200 ms), which no load-time sample (u = k/128) hits.
    [[nodiscard]] EffectDocument UnsampledVolumeFailure()
    {
        const auto parsed = ChartParser{}.ParseEffect(R"([Interpolation]
Singular: 1/(u-0.1)^2
[Sounds]
1,0/1,Area,2,0/1,#Volume HitSound,From=0.5,To=0.5,Curve=Singular
)",
                                                      "curve-failure.yme");
        Check(parsed.Succeeded(), "The curve failure fixture must pass load-time validation.");
        return parsed.document;
    }

    void TestCurveFailureStatus(ScreenVisual2DManager &visuals, const EngineServices &services, TextCatalog &texts)
    {
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 120;
        const auto effects = UnsampledVolumeFailure();
        {
            // The Compose lanes sample through TrackValueAt: From before any good value, then the last good one.
            const auto document = MakeEditor(pattern, effects);
            const auto track = BuildAutomationTrack(document, EffectCommandType::BusVolume, "HitSound", false);
            const double good = 1 / ((.05 - .1) * (.05 - .1));
            EditorDisplayValues display;
            Check(TrackValueAt(track, display, RhythmTime{200'000}, 1) == .5 &&
                      std::abs(TrackValueAt(track, display, RhythmTime{100'000}, 1) - good) < 1e-6 &&
                      std::abs(TrackValueAt(track, display, RhythmTime{200'000}, 1) - good) < 1e-6,
                  "A lane must draw a failing curve at its last good value, else its From value, without throwing.");
        }
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const UiTheme &theme = *themeOwner;
        EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(pattern, effects));
        state.Initialize();
        // The Volume head shows the value at the cursor, which sits on the failing point.
        Accept(state.Seek(200));
        ChartLoadWorkers previewWorkers; // Before the view, which borrows them.
        const auto viewOwner = std::make_unique<EditorView>(visuals, state, texts, skin, theme, previewWorkers);
        EditorView &view = *viewOwner;
        view.Initialize(services);
        Check(state.Status() ==
                  EditorMessage::Literal("curve-failure.yme:4 [HitSound] Interpolation result must be finite."),
              "A curve failure must reach the status line with its YME line instead of failing the build.");
        state.SetStatus(EditorMessage::Literal("Later status."));
        view.Build();
        view.Build();
        Check(state.Status() == EditorMessage::Literal("Later status."),
              "A curve failure drawn again must not be reported again.");
        view.Shutdown();
        Check(visuals.CanvasCount() == 0, "The curve failure view must release its canvases.");
    }

    void TestSeekAndEffectEdits()
    {
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"),
                              MakeEditorPtr(PatternDocument{}));
        state.FinishBuild();
        Accept(state.SetDivision(8));
        Check(state.Score().division == 8 && state.NeedsRebuild(), "Grid setting must request its own rebuild.");
        state.FinishBuild();
        const bool badDivision = state.SetDivision(1025).has_value();
        Check(badDivision && state.Score().division == 8 && !state.NeedsRebuild(),
              "Rejected grid settings must not change state or request a rebuild.");
        state.ShowView(ComposeView::Realtime);
        Check(state.Score().View() == ComposeView::Realtime && state.NeedsRebuild(), "View mode changes must request a rebuild.");
        Accept(state.Seek(-1000));
        for (const double invalid :
             {1e12, 1e100, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()})
        {
            const bool rejected = state.Seek(invalid).has_value();
            Check(rejected && state.TimeMilliseconds() == -1000, "Invalid seek must preserve the previous time.");
        }
        state.EditEffectForm([&](auto &draft) { draft.selection = EffectCommandType::ScrollSpeed; });
        state.EditEffectForm([&](auto &draft) { draft.beginValue = "2"; });
        state.EditEffectForm([&](auto &draft) { draft.endMeasure = "2"; });
        state.EditEffectForm([&](auto &draft) { draft.endFraction = "0/4"; });
        state.EditEffectForm([&](auto &draft) { draft.endValue = "3"; });
        state.EditEffectForm([&](auto &draft) { draft.curve = AutomationCurve::Linear; });
        Accept(state.ApplyEffect());
        state.EditEffectForm([&](auto &draft) { Check(!draft.Load(state.Document().Effects(), 0), "The row loads."); });
        Check(state.EffectForm().endMeasure == "2" && state.EffectForm().endFraction == "0/1" &&
                  SameCurve(state.EffectForm().curve, AutomationCurve::Linear),
              "Named effect fields lost the region/curve during row selection.");
        const auto revision = state.Document().Revision();
        state.EditEffectForm([&](auto &draft) { draft.beginValue = "0"; });
        const bool rejected = state.ApplyEffect().has_value();
        Check(rejected && state.Document().Revision() == revision &&
                  state.Document().Effects().commands.front().beginValue == 2,
              "Invalid effect draft must leave the document unchanged.");
        Accept(state.RemoveEffect(0));
        Check(state.Document().Effects().commands.empty(), "Effect row deletion failed.");
        // Note and Overall speeds take an Area like Scroll (FMT-01.20).
        for (const auto type : {EffectCommandType::NoteSpeed, EffectCommandType::OverallSpeed})
        {
            state.EditEffectForm([&](auto &draft) {
                draft.selection = type;
                draft.beginValue = "2";
                draft.endMeasure = "2";
                draft.endFraction = "0/4";
                draft.endValue = "0.5";
                draft.curve = AutomationCurve::Linear;
            });
            Accept(state.ApplyEffect());
            const auto &made = state.Document().Effects().commands.front();
            Check(made.Type() == type && made.endPosition.has_value() && made.endValue == .5,
                  "Note and Overall speeds take an Area in the editor.");
            Accept(state.RemoveEffect(0));
        }
        state.EditTimingForm([&](auto &draft) { draft.bpm = "180"; });
        Accept(state.ApplyBpm());
        Check(state.Document().Pattern().timing.front().value == 180, "Timing command failed.");
        Accept(state.RemoveTiming(0));
        Check(state.Document().Pattern().timing.empty(), "Timing deletion failed.");
    }

    void TestInspectorMusicalTiming()
    {
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        const TestCatalogs catalogs{assets};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"),
                              MakeEditorPtr(PatternDocument{}));
        Accept(state.AddNote({0, {}}, 12, MusicalPosition{0, {1, 4}}));
        const auto id = state.Document().Notes().front().note.sourceOrder;
        TaikoEditorNoteInspector inspector;
        inspector.Select(state.Document(), id);
        inspector.Form().tool = 1;
        const auto initialRevision = state.Document().Revision();
        const bool groupRejected = inspector.Apply(state).has_value();
        Check(groupRejected && state.Document().Revision() == initialRevision && state.Document().Notes().size() == 2,
              "Changing to another tool group must preserve the source note and its paired end.");
        inspector.Form().tool = 14;
        inspector.Form().startMeasure = "2";
        inspector.Form().startBeat = "1/8";
        inspector.Form().endMeasure = "3";
        inspector.Form().endBeat = "1/4";
        Accept(inspector.Apply(state));
        const auto selected = *state.Document().FindNote(id);
        Check(selected.head.note.position == MusicalPosition{1, {1, 8}} && selected.tail &&
              selected.tail->note.position == MusicalPosition{2, {1, 4}},
              "Musical input must use one-based measures, exact whole-note fractions and preserve the paired end.");
        Check(selected.head.note.keyType == 14 && selected.tail->note.keyType == 14 &&
              selected.head.timing == RhythmTime{2'250'000},
              "Musical input must use one-based measures, exact whole-note fractions and preserve the paired end.");
        Check(selected.tail->timing == RhythmTime{4'500'000},
              "Musical input must use one-based measures, exact whole-note fractions and preserve the paired end.");
        const std::array selectedNote{id};
        state.SelectNotes(selectedNote);
        for (const auto language : {Language::Korean, Language::English})
        {
            RecordingForm panel;
            state.Mode().ShowNotePanel(panel, state, catalogs.Get(language));
            const auto fields = panel.Fields();
            Check(panel.Shows(catalogs.Get(language).Get("Editor.position")) && panel.Shows(L"2250.000 ms") &&
                      std::ranges::none_of(fields, [](const auto *field)
                                           { return field->text.find(L"ms") != std::wstring::npos; }),
                  "The inspector must localize musical fields and leave derived milliseconds read-only.");
        }
        // BPM edits recompile time without changing the selected musical source or its IDs.
        state.EditTimingForm([&](auto &draft) { draft.measure = "2"; });
        state.EditTimingForm([&](auto &draft) { draft.fraction = "0/1"; });
        state.EditTimingForm([&](auto &draft) { draft.bpm = "180"; });
        Accept(state.ApplyBpm());
        static_cast<void>(inspector.Read(state.Document()));
        Check(inspector.Form().startMeasure == "2" && inspector.Form().startBeat == "1/8" &&
              state.Document().FindNote(id)->tail->note.sourceOrder == selected.tail->note.sourceOrder,
              "Timeline changes must refresh derived times while retaining source coordinates and paired IDs.");
        Check(state.Document().FindNote(id)->head.timing == RhythmTime{2'166'667},
              "Timeline changes must refresh derived times while retaining source coordinates and paired IDs.");
        const auto revision = state.Document().Revision();
        for (int invalid = 0; invalid < 5; ++invalid)
        {
            inspector.Select(state.Document(), id);
            auto &draft = inspector.Form();
            if (invalid == 0)
                draft.startMeasure = "0";
            if (invalid == 1)
                draft.startMeasure = "100001";
            if (invalid == 2)
                draft.startBeat = "1/1";
            if (invalid == 3)
                draft.startBeat = "250ms";
            if (invalid == 4)
            {
                draft.endMeasure = draft.startMeasure;
                draft.endBeat = draft.startBeat;
            }
            const bool rejected = inspector.Apply(state).has_value();
            Check(rejected && state.Document().Revision() == revision &&
                  state.Document().FindNote(id)->head.note.position == selected.head.note.position,
                  "Invalid musical fields must preserve both endpoints and all document caches.");
            Check(state.Document().FindNote(id)->tail->note.position == selected.tail->note.position,
                  "Invalid musical fields must preserve both endpoints and all document caches.");
        }
        inspector.Select(state.Document(), id);
        inspector.Form().tool = 12;
        inspector.Form().startMeasure = "4";
        inspector.Form().startBeat = "3/8";
        inspector.Form().endMeasure = "5";
        Accept(inspector.Apply(state));
        Check(state.Document().Notes().size() == 2 && state.Document().FindNote(id)->tail &&
              state.Document().FindNote(id)->head.note.position == MusicalPosition{3, {3, 8}},
              "Changing variants must retain the paired end IDs and update both musical positions in the index.");
        Check(state.Document().FindNote(id)->tail->note.sourceOrder == selected.tail->note.sourceOrder &&
              NotesInMeasures(state.Document(), 1, 3).empty() && NotesInMeasures(state.Document(), 3, 5).size() == 2,
              "Changing variants must retain the paired end IDs and update both musical positions in the index.");
    }

    void TestRealtimeIgnoresScrollEffects()
    {
        auto pattern = PatternDocument{};
        pattern.baseBpm = 120;
        pattern.timing = {{{2, {}}, TimingDirectiveType::Bpm, 240}};
        pattern.notes = {{{0, {1, 4}}, 1}, {{1, {}}, 11, 1}, {{3, {}}, 11, 2}, {{4, {}}, 1}};
        const auto parsed = ChartParser{}.ParseEffect(R"([Interpolation]
Dip: 1-3*u*(1-u)
[Speed]
1,0/1,Area,9,0/1,#ScrollSpeed,From=1,To=2,Curve=Linear
1,0/1,Area,9,0/1,#NoteSpeed,From=1,To=1,Curve=Dip
)");
        Check(parsed.Succeeded(), "Realtime scroll-effect regression fixture must parse.");
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        const TestCatalogs catalogs{assets};
        EditorWorkspace baseline(skin, CreateEditorMode("Taiko"), MakeEditorPtr(pattern));
        EditorWorkspace state(skin, CreateEditorMode("Taiko"),
                              MakeEditorPtr(pattern, parsed.document));
        Check(state.Document().Notes().back().scrollMultiplier < 1 &&
                  state.Document().ScrollDistance(RhythmTime{1'000'000}, {}) > 1'000'000,
              "The fixture must retain active Whole and custom Separate effects in the chart.");
        baseline.ShowView(ComposeView::Realtime);
        state.ShowView(ComposeView::Realtime);
        for (const double zoom : {.25, .5, 1., 2., 4.})
            for (const double time : {0., 1000., 2500., 4500., 5500.})
            {
                Accept(baseline.SetRealtimeZoom(zoom));
                Accept(state.SetRealtimeZoom(zoom));
                Accept(baseline.Seek(time));
                Accept(state.Seek(time));
                RecordingCanvas expected, actual;
                baseline.Mode().DrawChart(expected, baseline, catalogs.Get(Language::Korean));
                state.Mode().DrawChart(actual, state, catalogs.Get(Language::Korean));
                Check(actual.rectangles.size() == expected.rectangles.size(),
                      "Scroll effects must not change realtime note, long-body or grid visibility.");
                for (std::size_t i = 0; i < expected.rectangles.size(); ++i)
                {
                    const auto &a = actual.rectangles[i], &b = expected.rectangles[i];
                    Check(std::abs(a.x - b.x) < .01F && std::abs(a.y - b.y) < .01F &&
                          std::abs(a.width - b.width) < .01F,
                          "Realtime notes, long bodies and grids must use the same time axis with or without effects.");
                    Check(std::abs(a.height - b.height) < .01F,
                          "Realtime notes, long bodies and grids must use the same time axis with or without effects.");
                }
            }
        Accept(state.SetRealtimeZoom(1));
        Accept(state.Seek(5000));
        state.SelectTool(1);
        RecordingCanvas canvas;
        state.Mode().DrawChart(canvas, state, catalogs.Get(Language::Korean));
        Accept(state.Mode().EditScore(state, {JudgeX + WholeNotePixels / 2, LaneY}, true));
        Check(state.Document().Notes().size() == 3,
              "Deleting at the uniform time coordinate must find the note despite its speed effects.");
        canvas.rectangles.clear();
        state.Mode().DrawChart(canvas, state, catalogs.Get(Language::Korean));
        Accept(state.Mode().EditScore(state, {JudgeX + WholeNotePixels / 2, LaneY}, false));
        Check(state.Document().Notes().size() == 4 &&
                  state.Document().Notes().back().note.position == MusicalPosition{4, {}},
              "Placement must snap to the uniform time grid under Whole and custom Separate effects.");
    }

    // New difficulty: Metadata only until Create, which writes the pair and continues on it.
    // Risk report item 2: song select opens the chart the way the editor will, on a worker, and keeps a chart that
    // does not open instead of letting the editor Scene throw. A chart with no notes still opens (play rejects it).
    void TestEditorDocumentLoader()
    {
        namespace fs = std::filesystem;
        const ScopedTestFolder fixture(fs::temp_directory_path() / L"youmu-editor-loader", L"open");
        const auto broken = fixture.Path() / L"broken.ymp";
        const auto empty = fixture.Path() / L"empty.ymp";
        std::ofstream(broken, std::ios::binary) << "[Metadata]\nBase BPM: 120\n[Difficulty]\nMode: Mania\n";
        std::ofstream(empty, std::ios::binary) << "[Metadata]\nBase BPM: 120\n[Difficulty]\nMode: Taiko\n";
        ChartLoadWorkers workers;
        const auto open = [&workers](const fs::path &path)
        {
            GameplayLaunchRequest request;
            request.patternPath = path;
            request.mode = "Taiko";
            EditorDocumentLoader loader(workers);
            loader.Start(request);
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
            std::optional<EditorDocumentLoader::Result> result;
            while (!result && std::chrono::steady_clock::now() < deadline)
            {
                result = loader.Poll();
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
            }
            Check(result.has_value(), "The editor chart load finishes on its worker.");
            return std::move(*result);
        };
        const auto failed = open(broken);
        Check(std::holds_alternative<std::string>(failed) && !std::get<std::string>(failed).empty(), "A chart the editor cannot open returns its error.");
        const auto opened = open(empty);
        Check(std::holds_alternative<std::unique_ptr<IEditorDocument>>(opened) &&
                  std::get<std::unique_ptr<IEditorDocument>>(opened) != nullptr, "A chart with no notes opens in the editor.");
        auto store = std::make_shared<GameplayLaunchStore>();
        GameplayLaunchRequest request;
        request.patternPath = empty;
        request.mode = "Taiko";
        store->SetValidatedDocument(request, MakeEditorPtr(PatternDocument{}));
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        EditorWorkspace workspace(skin, store->Snapshot(), nullptr, store->TakeValidatedDocument());
        workspace.Initialize();
        Check(!store->TakeValidatedDocument() && workspace.Document().Notes().empty(),
              "The editor takes the document song select opened instead of parsing the chart again.");
    }

    // An editor save moves the pattern's records to the version it wrote (DATA-01.15): new bytes hide the records at
    // once, the earlier bytes again show them, and the count the editor asks with is what the save deletes.
    void TestEditorSaveRecordVersions()
    {
        namespace fs = std::filesystem;
        const ScopedTestFolder fixture(fs::temp_directory_path() / L"youmu-editor-records", L"save");
        const auto chart = fixture.Path() / L"chart.ymp";
        auto database = fixture.Path() / L"plays.sqlite3";
        std::ofstream(chart, std::ios::binary) << "Version: 1\nMode: Taiko\nBase BPM: 120\n[Pattern]\n0/1,1,0\n";
        auto parsed = ChartParser{}.ParsePatternFile(chart);
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(std::move(parsed.document)));
        state.UseRecords(database);
        const auto shown = [&]
        {
            return record_results::Records(PlayRecordStore(database).Query(record_results::ChartOfFiles(chart), "Taiko", "", 0, 10)).size();
        };
        const auto play = [&]
        {
            PlayRecord record;
            record.patternPath = chart;
            record.mode = "Taiko";
            record.totalNotes = record.processedNotes = 1;
            const auto &effectFile = state.Document().Pattern().effectFile;
            const auto effectHash = effectFile.empty() ? std::nullopt : TryChartFileHash(fixture.Path() / effectFile);
            record.chartVersion = ChartVersionOf(TryChartFileHash(chart).value(), effectHash).value();
            record_results::Saved(PlayRecordStore(database), record);
        };
        // The file is not as the editor would write it. A save without a change leaves it, and its records shown.
        play();
        play();
        const auto opened = TryChartFileHash(chart);
        const auto unchangedSave = [&](const char *const message)
        {
            const auto saves = state.Saves();
            Check(state.RecordsDeletedBySave() == 0 && !state.Save(), message);
            Check(state.Saves() == saves + 1 && !state.Document().Dirty(), "It is a save to the screen all the same.");
            Check(TryChartFileHash(chart) == opened && shown() == 2 && !state.Request().effectPath, message);
        };
        unchangedSave("A save without an edit leaves the chart and its records.");
        Accept(state.SetPatternOffset(10));
        state.Undo();
        unchangedSave("A save after an Undo to the opened chart leaves the chart and its records.");
        Accept(state.SetPatternOffset(10));
        Accept(state.SetPatternOffset(0));
        Check(state.Document().Dirty(), "The old value typed again is an edit.");
        unchangedSave("Saving the old value typed again leaves the chart and its records.");
        Accept(state.SetPatternOffset(5));
        Check(!state.Save() && shown() == 0, "A save of an edit hides the opened chart's records.");
        Accept(state.SetPatternOffset(0));
        // The chart is in the editor's form from here on, with records of its own.
        database = fixture.Path() / L"plays-again.sqlite3";
        state.UseRecords(database);
        Check(!state.Save() && shown() == 0, "The chart is saved in the editor's form.");
        play();
        play();
        Check(shown() == 2 && state.RecordsDeletedBySave() == 0, "Saving the same bytes again deletes nothing.");
        Accept(state.SetPatternOffset(10));
        Check(state.RecordsDeletedBySave() == 0 && !state.Save() && shown() == 0,
              "A save of other bytes hides the records at once and deletes none.");
        play();
        Accept(state.SetPatternOffset(0));
        Check(state.RecordsDeletedBySave() == 0 && !state.Save() && shown() == 2,
              "Saving the earlier bytes again shows their records.");
        Accept(state.SetPatternOffset(20));
        Check(state.RecordsDeletedBySave() == 1, "A third version would delete the previous version's one record.");
        Check(!state.Save() && shown() == 0, "Saved, it hides the shown records.");
        Accept(state.SetPatternOffset(10));
        Check(state.RecordsDeletedBySave() == 0 && !state.Save() && shown() == 0,
              "The deleted version's bytes again show nothing.");
        Accept(state.SetPatternOffset(0));
        Check(!state.Save() && shown() == 2,
              "Unplayed versions in between do not replace the kept one: its bytes again show its records.");
    }

    void TestNewDifficultyDraft()
    {
        namespace fs = std::filesystem;
        const ScopedTestFolder fixture(fs::temp_directory_path() / L"youmu-editor-new", L"draft");
        const auto &root = fixture.Path();
        const auto songFolder = root / L"가수 - 음악";
        const auto music = songFolder / L"Music/음악.ymm";
        fs::create_directories(music.parent_path());
        std::ofstream(music, std::ios::binary) << "Version: 1\nFile: sample.wav\nMusic Name 1: Test\nArtist 1: Test\n";
        std::ofstream(songFolder / L"Music/sample.wav", std::ios::binary) << "fixture";
        const auto parsedMusic = ChartParser{}.ParseMusicFile(music);
        Check(parsedMusic.Succeeded(), "New difficulty fixture YMM must parse.");
        GameplayLaunchRequest request;
        request.mode = "Taiko";
        request.songsRoot = root;
        request.musicPath = songFolder / L"Music/sample.wav";
        request.editorNewDifficulty =
            std::make_shared<const SongCatalogEntry>(
                SongCatalogEntry{music, *request.musicPath, parsedMusic.document, {}});
        // The drafts outlive draftOf: the skin they borrow is the test's.
        const BuiltInAssets assets = InstallTestAssets();
        const SkinSetSelection skin{assets};
        const auto draftOf = [&](const char *name) {
            auto state = std::make_unique<EditorWorkspace>(skin, request);
            state->Initialize();
            auto pattern = state->Document().Pattern();
            pattern.name = name;
            pattern.makers = {PatternMaker{"Tester"}};
            auto effects = state->Document().Effects();
            effects.hitSounds["1"] = "custom.wav";
            Accept(state->Replace(std::move(pattern), std::move(effects)));
            return state;
        };

        auto state = draftOf("Fresh");
        Check(state->Creating() && state->Document().Dirty() && state->Tab() == EditorTab::Metadata,
              "A new difficulty must open on Metadata as an uncreated draft.");
        Check(state->MusicMetadataPath() == music, "The draft must use the YMM of the song it will be created in.");
        state->SelectTab(EditorTab::Compose);
        Check(state->Tab() == EditorTab::Metadata, "Compose and Audio must wait for Create.");
        AcceptSave(state->Save());
        const auto folder = songFolder / L"Chart/Tester - Fresh";
        Check(!state->Creating() && !state->Document().Dirty() && state->Document().SourcePath().parent_path() == folder,
              "Create must write the pair and continue editing the created file.");
        Check(state->MusicMetadataPath() == music, "The created difficulty must find its YMM from its own folder.");
        const auto effects = ChartParser{}.ParseEffectFile(*state->Request().effectPath);
        Check(effects.Succeeded() && effects.document.hitSounds.contains("1"),
              "A hit sound table typed before Create must be saved into the new YME.");
        state->SelectTab(EditorTab::Compose);
        Check(state->Tab() == EditorTab::Compose, "Created difficulties must unlock every tab.");

        // A refused Create leaves no files behind and keeps every typed value.
        auto duplicate = draftOf("Fresh");
        const auto saved = duplicate->Save();
        const auto *failure = saved ? std::get_if<CreationFailure>(&*saved) : nullptr;
        const bool refused = failure && failure->reason == Failure::ExistingFolder;
        Check(refused && duplicate->Creating() && duplicate->Document().Pattern().name == "Fresh",
              "A refused Create must keep the draft unchanged.");
        Check(duplicate->Document().Effects().hitSounds.contains("1"),
              "A refused Create must keep the draft unchanged.");

        // Song values typed before Create are written into the song's YMM with the new pair (EDIT-01.25).
        auto withSong = draftOf("Song");
        Check(withSong->Document().Music() && withSong->Document().Music()->sourcePath == music,
              "The draft holds the YMM of the song it will be created in.");
        auto edited = *withSong->Document().Music();
        edited.romanizedName = "Ongaku";
        Accept(withSong->ReplaceMusic(std::move(edited)));
        AcceptSave(withSong->Save());
        const auto reread = ChartParser{}.ParseMusicFile(music);
        Check(reread.Succeeded() && reread.document.romanizedName == "Ongaku",
              "Create saves the song values typed before it into the YMM.");
        Check(!withSong->Creating() && !withSong->Document().Dirty(),
              "After Create the song values are saved with the new pair.");

        // The editor's preview and analysis take the mode's hit sounds from the chosen skin, as play does (Assets.md).
        const auto soundSkin = assets.UserAssetRoot() / "Skins" / "Editor Sound Skin";
        fs::create_directories(soundSkin / "Own");
        fs::copy_file(assets.Root() / "assets/skins/Default Skin/HitSounds/TaikoMode/kat.wav", soundSkin / "Own/don.wav",
                      fs::copy_options::overwrite_existing);
        std::ofstream(soundSkin / "skin.ini", std::ios::binary) << "[Folders]\nHitSounds=Own\n[HitSounds]\nTaiko.Don=don.wav\n";
        SkinSetSelection chosen{assets};
        chosen.Initialize(L"Editor Sound Skin");
        const auto listed = withSong->Mode().AudioFiles(withSong->Document(), request, chosen);
        for (const ModeHitSoundFile &sound : TaikoPresentation.hitSounds)
            Check(listed.files.at(sound.soundIds.front()) == chosen.Sound("HitSounds", sound.skinSound),
                  "The editor lists every hit sound of the mode as the skin names it.");
        Check(listed.files.at(DonHit) == soundSkin / "Own/don.wav",
              "The editor plays and analyses the chosen skin's own hit sound.");
        fs::remove_all(soundSkin);
    }
    // The tool bar's keys (L8): Q and W pick a side and 1..5 a tool of the current side; the current tool's key cycles
    // its variants; each side comes back with the tool it had. Keys the current side has no tool for do nothing.
    void TestToolKeyOrder()
    {
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(PatternDocument{}));
        auto &mode = static_cast<TaikoEditorMode &>(state.Mode());
        Check(mode.CurrentTool() == SelectToolId, "The editor opens with Select.");
        // Q, 2 (Inspect), W (Don), 3 3 3 3 3 (the four rolls and back), 2 (Big Don), Q (Inspect kept), 1, W (Big Don
        // kept), 3 (the roll kept).
        constexpr std::array<std::pair<std::uint16_t, int>, 13> steps{{{'Q', SelectToolId},
                                                                        {'2', InspectToolId},
                                                                        {'W', 1},
                                                                        {'3', 11},
                                                                        {'3', 13},
                                                                        {'3', 12},
                                                                        {'3', 14},
                                                                        {'3', 11},
                                                                        {'2', 3},
                                                                        {'Q', InspectToolId},
                                                                        {'1', SelectToolId},
                                                                        {'W', 3},
                                                                        {'3', 11}}};
        for (const auto &[key, tool] : steps)
            Check(mode.HandleToolKey(state, key) && mode.CurrentTool() == tool, "A tool key picks the expected tool.");
        mode.HandleToolKey(state, 'Q');
        for (const std::uint16_t key : {'3', '4', '5', 'E'})
            Check(!mode.HandleToolKey(state, key) && mode.CurrentTool() == SelectToolId,
                  "The Q side has two tools; other keys change nothing.");
        // A long note being placed ends with a side change, as with any tool change.
        mode.HandleToolKey(state, 'W');
        Accept(state.PlaceNote({1, {}}));
        Check(state.Mode().HasPendingPlacement(), "The roll waits for its end.");
        Check(mode.HandleToolKey(state, 'Q') && !state.Mode().HasPendingPlacement(), "Q ends the unfinished roll.");
        // Stress: 10000 keys in a fixed pseudo-random order always leave a tool of the current side.
        std::uint32_t seed = 7;
        constexpr std::array<std::uint16_t, 7> keys{'Q', 'W', '1', '2', '3', '4', '5'};
        for (int step = 0; step < 10000; ++step)
        {
            seed = seed * 1664525U + 1013904223U;
            static_cast<void>(mode.HandleToolKey(state, keys.at((seed >> 16) % keys.size())));
            const bool note = Find(mode.CurrentTool()) != nullptr;
            const bool select = std::ranges::find(SelectTools, mode.CurrentTool()) != SelectTools.end();
            Check(note != select, "Every key leaves one known tool.");
        }
        std::cout << "Tool keys: Q 2 W 3 3 order, cycling, kept sides, unused keys, placement end, 10000 keys passed."
                  << std::endl;
    }

    // Each note group's variants place their note types (by key, by its button and by the variant row), and the
    // Inspector offers and applies the group's kinds. The tools fit the panel at every divider height.
    void TestTaikoToolGroups(TextCatalog &texts)
    {
        const std::array<std::vector<int>, GroupCount> groups{
            {{1, 2}, {3, 4, 5}, {11, 13, 12, 14}, {15, 16}, {17, 18}}};
        constexpr std::array<std::uint16_t, GroupCount> keys{'1', '2', '3', '4', '5'};
        for (std::size_t group = 0; group < groups.size(); ++group)
        {
            const BuiltInAssets assets = InstallTestAssets();
            SkinSetSelection skin{assets};
            EditorWorkspace state(skin, CreateEditorMode("Taiko"),
                                  MakeEditorPtr(PatternDocument{}));
            state.SelectTool(SelectToolId);
            Check(static_cast<TaikoEditorMode &>(state.Mode()).HandleToolKey(state, 'W'), "W picks the note side.");
            for (std::size_t variant = 0; variant <= groups[group].size(); ++variant)
            {
                // W already picked the first group's first variant.
                if (group > 0 || variant > 0)
                    Check(static_cast<TaikoEditorMode &>(state.Mode()).HandleToolKey(state, keys[group]),
                          "A grouped hotkey must be handled by the mode.");
                Accept(state.PlaceNote({static_cast<std::int64_t>(variant), {}}));
                const int expected = groups[group][variant % groups[group].size()];
                if (expected >= 11)
                    Accept(state.PlaceNote({static_cast<std::int64_t>(variant), {1, 4}}));
                const auto notes = NotesInMeasures(state.Document(), static_cast<std::int64_t>(variant),
                                                   static_cast<std::int64_t>(variant + 1));
                Check(notes.front()->note.keyType == (expected == 18 ? 17 : expected),
                      "Group cycling selected the wrong persisted note type.");
                if (expected == 18)
                    Check(notes.front()->note.extraData[0] == "Action=Kat", "Kat Buzz cycle lost its action.");
            }
            state.SelectTool(groups[group].front());
            RecordingCanvas palette;
            state.Mode().DrawTools(palette, state, texts);
            // The regions: Q, W, the five tools, then the group's variants.
            constexpr std::size_t FirstTool = 2, FirstVariant = FirstTool + GroupCount;
            Check(palette.actions.size() == FirstVariant + groups[group].size(),
                  "The bar has the two sides, five tools and the group's variants.");
            palette.actions[FirstTool + group]();
            const auto measure = static_cast<std::int64_t>(groups[group].size() + 1);
            Accept(state.PlaceNote({measure, {}}));
            const auto expected = groups[group][1];
            if (expected >= 11)
                Accept(state.PlaceNote({measure, {1, 4}}));
            const auto head = NotesInMeasures(state.Document(), measure, measure + 1).front()->note;
            Check(head.keyType == (expected == 18 ? 17 : expected),
                  "Pressing an active tool button must cycle its group.");
            palette.actions.back()();
            Check(static_cast<TaikoEditorMode &>(state.Mode()).CurrentTool() == groups[group].back(),
                  "A variant's cell makes it the tool.");

            // The inspector must share precisely the same six categories as the palette.
            const std::array headNote{head.sourceOrder};
            state.SelectNotes(headNote);
            for (std::size_t variant = 0; variant < groups[group].size(); ++variant)
            {
                RecordingForm panel;
                state.Mode().ShowNotePanel(panel, state, texts);
                const auto kinds =
                    std::ranges::find_if(panel.items, [](const auto &item) { return item.options != 0; });
                Check(kinds != panel.items.end() && kinds->options == groups[group].size(),
                      "The inspector offers the kinds of the note's category.");
                const std::size_t index = (variant + 2) % groups[group].size();
                kinds->choose(index);
                const int next = groups[group][index];
                panel.Press(panel.With(std::wstring(texts.Get("Editor.applyRow"))));
                Check(state.Document().FindNote(head.sourceOrder)->head.note.keyType == (next == 18 ? 17 : next),
                      "The inspector must apply each variant within its category.");
            }
            TaikoEditorNoteInspector inspector;
            inspector.Select(state.Document(), head.sourceOrder);
            const auto revision = state.Document().Revision();
            inspector.Form().tool = groups[(group + 1) % groups.size()].front();
            const bool rejected = inspector.Apply(state).has_value();
            Check(rejected && state.Document().Revision() == revision,
                  "Cross-category inspector drafts must not modify the chart.");

            state.SelectTool(11);
            Accept(state.PlaceNote({100, {}}));
            Check(state.Mode().HasPendingPlacement(), "Q test requires an unfinished long note.");
            Check(static_cast<TaikoEditorMode &>(state.Mode()).HandleToolKey(state, 'Q') &&
                      !state.Mode().HasPendingPlacement(),
                  "Q must activate selection and cancel an unfinished placement.");
            const auto notesBefore = state.Document().Notes().size();
            Accept(state.PlaceNote({100, {}}));
            Check(state.Document().Notes().size() == notesBefore && !state.Mode().HasPendingPlacement(),
                  "Q selection must not place another note or start another long note.");
        }

        // Every divider height (240..396) and the score's tools: the five buttons and the options column fit.
        namespace layout = editor_layout;
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(PatternDocument{}));
        state.SelectTool(1);
        std::vector<Rect> panels{layout::ScorePlaces(layout::BaseWidth).tools};
        for (int height = MinEditorSplitHeight; height <= MaxEditorSplitHeight; height += EditorSplitHeightStep)
            panels.push_back(layout::RealtimePlaces(layout::BaseWidth, height).tools);
        for (const Rect &panel : panels)
        {
            RecordingCanvas bar;
            bar.areas.tools = panel;
            state.Mode().DrawTools(bar, state, texts);
            const bool inside = std::ranges::all_of(bar.regions, [&panel](const Rect &r) {
                return r.y >= panel.y && r.y + r.height <= panel.y + panel.height;
            });
            Check(inside && bar.regions.size() == 2 + GroupCount + 2, "Every tool button stays inside the panel.");
        }
    }
} // namespace

namespace
{
    bool Near(float a, float b)
    {
        // Relative to the value: coordinates of a few hundred units carry float rounding near 1e-5.
        return std::abs(a - b) < .0001F * std::max(1.0F, std::abs(b));
    }
    bool NearAll(std::initializer_list<float> actual, std::initializer_list<float> expected)
    {
        return std::ranges::equal(actual, expected, Near);
    }

    // The Compose views keep in each range what play keeps of the whole chart (GAME-06: a long note overlapping an
    // earlier one is dropped even when the earlier one is outside the range), and count the Preview combo as the
    // whole chart up to the cursor does.
    void TestPlayableNotesMatchRangePairing()
    {
        for (const bool overlapping : {false, true})
        {
            PatternDocument pattern;
            pattern.mode = "Taiko";
            pattern.baseBpm = 120;
            std::size_t id = 0;
            for (std::int64_t m = 0; m < 24; ++m)
            {
                pattern.notes.push_back({{m, {}}, 1, 0, {}, {}, {}, id++});
                if (m % 4 != 1)
                    continue;
                pattern.notes.push_back({{m, {1, 4}}, 11, 1, {}, {}, {}, id++});
                pattern.notes.push_back({{m, {3, 4}}, 11, 2, {}, {}, {}, id++});
            }
            // A delay inside the long note at measure 13 puts its tail before its head; play drops both.
            pattern.timing.push_back({{13, {1, 2}}, TimingDirectiveType::DelayMilliseconds, -1500});
            // A head without a tail inside the roll at measure 9, and a roll starting inside it that ends past it.
            std::vector<std::size_t> overlapped;
            if (overlapping)
            {
                overlapped = {id, id + 1, id + 2};
                pattern.notes.push_back({{9, {1, 2}}, 12, 1, {}, {}, {}, id++});
                pattern.notes.push_back({{9, {5, 8}}, 11, 1, {}, {}, {}, id++});
                pattern.notes.push_back({{10, {1, 8}}, 11, 2, {}, {}, {}, id++});
            }
            auto document = MakeEditor(pattern);
            TaikoPlayableNotes playable;
            std::vector<const CompiledPatternNote *> found;
            constexpr RhythmTime Earliest{std::numeric_limits<RhythmTime::rep>::min() / 2};
            constexpr RhythmTime Latest{std::numeric_limits<RhythmTime::rep>::max()};
            // What play keeps of the whole chart, in authored order.
            document.NotesInTimeRange(Earliest, Latest, found);
            std::vector<CompiledPatternNote> copies;
            for (const auto *note : found)
                copies.push_back(*note);
            const auto kept = PlayableInSourceOrder(std::move(copies), document.Timeline());
            for (const auto dropped : overlapped)
                Check(std::ranges::none_of(kept, [dropped](const auto &note) { return note.note.sourceOrder == dropped; }),
                      "A long note starting inside an earlier one must be dropped with its tail.");
            const auto pairedRange = [&](RhythmTime begin, RhythmTime end) {
                document.NotesInTimeRange(begin, end, found);
                std::vector<std::size_t> ids;
                for (const auto &note : kept)
                    if (std::ranges::any_of(found, [&note](const auto *in) { return in->note.sourceOrder == note.note.sourceOrder; }))
                        ids.push_back(note.note.sourceOrder);
                return ids;
            };
            const auto [first, last] = document.NoteTimeRange().value();
            const auto step = std::max<RhythmTime::rep>(1, (last - first).count() / 40);
            for (auto begin = first - RhythmDuration{step}; begin <= last; begin += RhythmDuration{step})
                for (const auto length : {RhythmDuration{}, RhythmDuration{step}, RhythmDuration{step * 7}})
                {
                    std::vector<std::size_t> ids;
                    for (const auto *note : playable.InTimeRange(document, {1, document.Revision()}, begin, begin + length))
                        ids.push_back(note->note.sourceOrder);
                    Check(ids == pairedRange(begin, begin + length),
                          "The cached Taiko pairing must keep in a range what play keeps of the whole chart.");
                }
        }
    }

    // Editing one note of a chart must leave what pairing the whole chart again gives, after every edit.
    void TestPlayableNotesFollowEdits()
    {
        PatternDocument pattern;
        pattern.baseBpm = 120;
        constexpr std::size_t Measures = 24;
        std::size_t id = 0;
        for (std::size_t measure = 0; measure < Measures; ++measure)
            for (const int beat : {0, 1, 2, 3})
                pattern.notes.push_back({{static_cast<std::int64_t>(measure), Rational{beat, 4}}, 1 + beat % 2, 0, {}, {}, {}, id++});
        // Long notes, one of them inside another, and a span whose notes do not play.
        const auto longNote = [&](const std::int64_t measure, const Rational begin, const Rational end) {
            pattern.notes.push_back({{measure, begin}, 11, 1, {}, {}, {}, id++});
            pattern.notes.push_back({{measure, end}, 11, 2, {}, {}, {}, id++});
        };
        longNote(3, {1, 8}, {7, 8});
        longNote(3, {3, 8}, {15, 16});
        longNote(6, {1, 8}, {3, 8});
        pattern.timing.push_back({{9, {}}, TimingDirectiveType::DelayMilliseconds, -900});
        auto document = MakeEditor(pattern);
        TaikoPlayableNotes followed;
        constexpr RhythmTime Earliest{std::numeric_limits<RhythmTime::rep>::min() / 2};
        constexpr RhythmTime Latest{std::numeric_limits<RhythmTime::rep>::max()};
        const auto ids = [&](TaikoPlayableNotes &playable) {
            std::vector<std::size_t> result;
            for (const auto *note : playable.InTimeRange(document, {1, document.Revision()}, Earliest, Latest))
                result.push_back(note->note.sourceOrder);
            return result;
        };
        const auto verify = [&](const std::string &edit) {
            TaikoPlayableNotes whole;
            Check(ids(followed) == ids(whole), ("The kept notes must follow the edit: " + edit).c_str());
            std::size_t heads = 0;
            for (const auto &note : document.Pattern().notes)
                heads += note.actionType != 2;
            Check(document.HeadCount() == heads, ("The head count must follow the edit: " + edit).c_str());
        };
        verify("none");
        // A small generator with the same numbers in every run.
        std::uint32_t state = 20261203;
        const auto next = [&](const std::uint32_t limit) {
            state = state * 1664525U + 1013904223U;
            return (state >> 8U) % limit;
        };
        const auto anyId = [&] {
            const auto &notes = document.Notes();
            return notes[next(static_cast<std::uint32_t>(notes.size()))].note.sourceOrder;
        };
        constexpr int Edits = 400;
        int refused = 0;
        for (int edit = 0; edit < Edits; ++edit)
        {
            const auto kind = next(8);
            const MusicalPosition begin{static_cast<std::int64_t>(next(Measures)), Rational{static_cast<int>(next(96)), 97}};
            const MusicalPosition end{begin.measure + static_cast<std::int64_t>(next(3)), Rational{96, 97}};
            std::string name = "edit " + std::to_string(edit) + " kind " + std::to_string(kind);
            if (kind <= 1)
                refused += document.AddNote(begin, 1 + static_cast<int>(next(2))).has_value();
            else if (kind == 2)
                refused += document.AddNote(begin, 11, end).has_value();
            else if (kind == 3)
            {
                const std::size_t replaced = anyId();
                refused += document.AddNote(begin, 2, {}, {}, std::span{&replaced, 1}).has_value();
            }
            else if (kind == 4)
                document.DeleteNote(anyId());
            else if (kind == 5)
            {
                const auto found = document.FindNote(anyId()).value();
                auto head = found.head.note;
                head.position = begin;
                refused += document.UpdateNote(head.sourceOrder, head, found.tail ? std::optional{end} : std::nullopt).has_value();
            }
            else if (kind == 6)
                document.Undo();
            else
                document.Redo();
            verify(name);
        }
        Check(refused < Edits / 4, "Most edits of the test must be accepted.");
        // Two edits before the next look, and an edit of the whole document, are paired from the start.
        Accept(document.AddNote({20, Rational{1, 97}}, 1));
        Accept(document.AddNote({20, Rational{2, 97}}, 11, MusicalPosition{21, Rational{1, 97}}));
        verify("two edits at once");
        Accept(document.ReplaceTiming({{{0, {}}, TimingDirectiveType::Bpm, 240}}));
        verify("another tempo");
        Accept(document.AddNote({22, Rational{3, 97}}, 1));
        verify("a note after another tempo");
        auto replaced = document.Pattern();
        replaced.notes.resize(replaced.notes.size() / 2);
        Accept(document.Replace(replaced, document.Effects()));
        verify("another document");
        document.Undo();
        verify("the document before it");
    }

    // A chart BG covers the screen at its own size and then moves by its offset, as osu! places one: the size never
    // depends on the offset, and an offset leaves an edge on the side the image moves away from.
    void TestChartBackgroundBounds()
    {
        const Size screen{1280, 720};
        const auto bounds = [&](const Size image, const Point offset) {
            const auto placed = ChartBackgroundBounds(screen, image, offset);
            return std::array{placed.x, placed.y, placed.width, placed.height};
        };
        const auto same = [](const std::array<float, 4> actual, const std::array<float, 4> expected) {
            return std::ranges::equal(actual, expected, Near);
        };
        Check(same(bounds({1600, 900}, {}), {-640, -360, 1280, 720}), "A 16:9 BG without an offset fills a 16:9 screen.");
        Check(same(bounds({1600, 900}, {70, 30}), {-570, -330, 1280, 720}),
              "A positive offset moves the BG right and up at the same size, leaving the left and bottom edges.");
        Check(same(bounds({1600, 900}, {-70, -30}), {-710, -390, 1280, 720}),
              "A negative offset moves the BG left and down at the same size, leaving the right and top edges.");
        // A wide image keeps the full height; a tall one keeps the full width. The offset leaves edges on either.
        Check(same(bounds({2000, 500}, {0, -50}), {-1440, -410, 2880, 720}),
              "A wide BG fills the height and moves down, leaving a 50-high band at the top.");
        Check(same(bounds({500, 2000}, {100, 0}), {-540, -2560, 1280, 5120}),
              "A tall BG fills the width and moves right, leaving a 100-wide band on the left.");
        Check(same(bounds({1024, 768}, {0, -75}), {-640, -555, 1280, 960}),
              "A 4:3 BG fills a 16:9 screen's width and is 240 taller, so 75 down still reaches the top.");
        // The reported song: a 1600x849 BG moved 105 down. It covers at 720 high and leaves 105 black at the top.
        const auto reported = bounds({1600, 849}, {0, -105});
        Check(Near(reported[3], 720) && Near(reported[1] + reported[3], 255),
              "The authored offset moves a near-16:9 BG instead of only zooming it.");
        Check(same(bounds({}, {70, 30}), {-640, -360, 1280, 720}), "Without an image size the offset does not apply.");
        // An offset far past the screen moves the whole BG off it at the same size: only the backdrop shows.
        Check(same(bounds({1600, 900}, {5000, -5000}), {4360, -5360, 1280, 720}),
              "A huge offset keeps the covering size and moves the BG wholly off the screen.");

        // The editor's boxes. Preview lays the BG out in its own 1280x720 play screen, scaled into a picture of 427,
        // 640 or 704 wide (H 240, 360, 396): the layout above, whatever the picture. The Metadata box is its
        // column's width at 16:9 and cuts the image itself (CropChartBackground), with the offset at the box's scale.
        const auto columnWidth = (1280.0F - 48 * 3) * 1.15F / 3.05F;
        const Rect metadata{10, 20, columnWidth, columnWidth * 9 / 16};
        const float k = metadata.height / 720;
        const auto crop = [&](const std::optional<Size> image, const Point offset) {
            return CropChartBackground(metadata, image, {offset.x * k, offset.y * k});
        };
        const auto near4 = [](const Rect r, const std::array<float, 4> expected) {
            return std::ranges::equal(std::array{r.x, r.y, r.width, r.height}, expected, Near);
        };
        const auto uv = [](const ChartBackgroundCrop &part, const std::array<float, 4> expected) {
            return std::ranges::equal(std::array{part.uvScale.x, part.uvScale.y, part.uvOffset.x, part.uvOffset.y},
                                      expected, Near);
        };
        const Rect boxBounds = metadata;
        const auto whole = crop(Size{1600, 900}, {});
        Check(whole && near4(whole->bounds, {boxBounds.x, boxBounds.y, boxBounds.width, boxBounds.height}),
              "A 16:9 BG fills the Metadata box.");
        Check(whole && uv(*whole, {1, 1, 0, 0}), "A 16:9 BG shows the whole image in the box.");
        // 70 right and 30 up: the box's left and bottom edges are left, the image's right and top parts cut.
        const auto moved = crop(Size{1600, 900}, {70, 30});
        Check(moved && near4(moved->bounds, {metadata.x + 70 * k, metadata.y, metadata.width - 70 * k,
                                             metadata.height - 30 * k}),
              "A moved BG leaves the edges it moves away from, as the play screen does.");
        Check(moved && uv(*moved, {1 - 70.0F / 1280, 1 - 30.0F / 720, 0, 30.0F / 720}),
              "The box shows the part of the image the play screen shows.");
        // 4:3 is 1280x960 on the play screen: 240 more than the screen, half of it cut at each end.
        const auto tall = crop(Size{1024, 768}, {});
        Check(tall && near4(tall->bounds, {boxBounds.x, boxBounds.y, boxBounds.width, boxBounds.height}),
              "A 4:3 BG fills the box.");
        Check(tall && uv(*tall, {1, .75F, 0, .125F}), "A 4:3 BG shows its middle three quarters in the box.");
        const auto low = crop(Size{1024, 768}, {0, -75});
        Check(low && near4(low->bounds, {boxBounds.x, boxBounds.y, boxBounds.width, boxBounds.height}),
              "75 down still reaches the box's top, as on the play screen.");
        Check(low && uv(*low, {1, .75F, 0, 45.0F / 960}), "It shows the part 75 lower.");
        Check(!crop(Size{1600, 900}, {5000, -5000}), "A BG moved wholly off the box draws nothing.");
        Check(!crop(std::nullopt, {70, 30}) && !crop(Size{0, 900}, {}), "Without an image size nothing is drawn.");
    }

    // Every image is read for the screen pixels its box covers.
    void TestImageBoxes()
    {
        // The Metadata BG box (and every image read at its box) asks for the box's screen pixels.
        const ImageFit thumbnail = ImageFitFor({128, 72}, 1.5F);
        Check(thumbnail.coverWidth == 192 && thumbnail.coverHeight == 108 && ImageFitStep(thumbnail) == 256,
              "A 128x72 box at 1.5x covers 192x108 screen pixels, the 256 step.");
        Check(ImageFitFor({100.2F, 10}, 1).coverWidth == 101 && ImageFitFor({10, 10}, 0).coverWidth == 0,
              "Partial pixels round up; no scale asks for nothing.");
        Check(ImageFitGrew(thumbnail, ImageFitFor({128, 72}, 4)) && !ImageFitGrew(thumbnail, ImageFitFor({128, 72}, 2)) &&
                  !ImageFitGrew(thumbnail, ImageFitFor({128, 72}, 1)),
              "Only a scale past the step reads again; a smaller or same-step scale keeps the image.");
        Check(!ImageFitGrew({}, ImageFitFor({128, 72}, 4)), "An image read at the file's size is never read again for a fit.");
    }

    // The realtime lane: notes and the judgement circle stay in the band, a big note 1.5 normal heads; the captions
    // above it are the measure numbers and the long note's; a press anywhere in the edit area's height edits the lane
    // as one on the notes does.
    void TestLaneArrangement(const TestCatalogs &catalogs)
    {
        PatternDocument pattern;
        pattern.baseBpm = 120;
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(pattern));
        state.ShowView(ComposeView::Realtime);
        Accept(state.AddNote({0, {}}, static_cast<int>(TaikoNoteType::BigDon)));
        Accept(state.AddNote({0, {1, 4}}, static_cast<int>(TaikoNoteType::Don)));
        Accept(state.AddNote({0, {1, 2}}, static_cast<int>(TaikoNoteType::BigRoll), MusicalPosition{1, {}}));
        Accept(state.Seek(0));
        RecordingCanvas lane;
        state.Mode().DrawChart(lane, state, catalogs.Get(Language::English));
        float tallest = 0;
        for (const Rect &image : lane.imageRectangles)
        {
            Check(image.y >= NotesTop - .01F && image.y + image.height <= NotesTop + NotesHeight + .01F,
                  "Notes and the judgement circle stay in the band.");
            tallest = std::max(tallest, image.height);
        }
        Check(Near(tallest, NormalHead * 1.5F), "A big note is 1.5 normal heads.");
        const auto numbers = std::ranges::count_if(lane.labels, [](const std::wstring &label) {
            return !label.empty() && std::ranges::all_of(label, [](const wchar_t c) { return c >= L'0' && c <= L'9'; });
        });
        Check(numbers >= 1 && std::ranges::count(lane.labels, std::wstring{L"1"}) == 1,
              "The measure numbers stand over the band.");
        Check(lane.labels.size() == static_cast<std::size_t>(numbers) + 1, "The long note has its caption.");

        // Placing, then erasing, at the edit area's top, on the notes and at its bottom: only the press's time counts.
        // At 25% spacing measure 2's 1/4 is well inside the area.
        state.SelectTool(1);
        Accept(state.SetRealtimeZoom(.25));
        const float placeX = JudgeX + WholeNotePixels * .25F * 1.25F;
        const auto count = state.Document().Notes().size();
        const auto redraw = [&] { state.Mode().DrawChart(lane, state, catalogs.Get(Language::English)); };
        for (const float y : {LaneTop + 2, LaneY, LaneTop + LaneHeight - 2})
        {
            redraw();
            Accept(state.Mode().EditScore(state, {placeX, y}, false));
            Check(state.Document().Notes().size() == count + 1 &&
                      state.Document().Notes().back().note.position == MusicalPosition{1, {1, 4}},
                  "A press anywhere in the edit area's height places the note of its time.");
            redraw();
            Accept(state.Mode().EditScore(state, {placeX + NormalHead, y}, true));
            Check(state.Document().Notes().size() == count + 1, "An erasing press beside the note leaves it.");
            Accept(state.Mode().EditScore(state, {placeX + 3, y}, true));
            Check(state.Document().Notes().size() == count, "An erasing press over or under the note erases it.");
        }
        // A double-click or a Ctrl press with Select picks the note of its time in the lane, and nothing above or
        // below.
        state.SelectTool(SelectToolId);
        redraw();
        const float donX = JudgeX + WholeNotePixels * .25F * .25F;
        for (const float outside : {LaneTop - 3, LaneTop + LaneHeight + 3})
        {
            Accept(state.Mode().ActivateScore(state, {donX, outside}));
            state.Mode().ToggleScoreNote(state, {donX, outside});
        }
        Check(state.TimeMilliseconds() == 0 && state.SelectedNoteIds().empty(),
              "Presses outside the edit area pick nothing.");
        state.Mode().ToggleScoreNote(state, {donX, LaneTop + LaneHeight - 2});
        Check(state.SelectedNoteIds().size() == 1, "Ctrl at the area's bottom adds the note above it.");
        Accept(state.Mode().ActivateScore(state, {donX, LaneTop + LaneHeight - 2}));
        Check(state.TimeMilliseconds() == 500, "A double-click at the area's bottom moves the cursor to the note above.");

        std::cout << "Editor lane: notes in the band, measure numbers and caption over it, presses over the whole area "
                     "passed."
                  << std::endl;
    }

    // The Metadata tab shows the BG as the play screen does, in a 16:9 box as wide as its column, with the chart's
    // offset at the box's scale; a song without a BG shows the box with NO IMAGE.
    void TestChartBackgroundPreviews(TextCatalog &texts)
    {
        PatternDocument pattern;
        pattern.backgroundOffsetX = 30;
        pattern.backgroundOffsetY = -20;
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(pattern));
        for (const float width : {1280.0F, 1680.0F})
        {
            RecordingCanvas metadata;
            metadata.areas.background = "Chart BG.png";
            metadata.areas.body = {0, editor_layout::BodyTop, width, editor_layout::BodyHeight};
            state.Mode().DrawMetadata(metadata, state, texts);
            Check(metadata.covered.size() == 1, "The Metadata tab draws the BG once.");
            if (metadata.covered.empty())
                return;
            const auto &[box, offset] = metadata.covered.front();
            // Four columns (Song, Pattern, Files, Hit sounds) share the body after two 24 insets and three 48 gaps.
            const float columnWidth = (width - 24 * 2 - 48 * 3) * 1.05F / 3.85F;
            Check(Near(box.width, columnWidth) && Near(box.height, columnWidth * 9 / 16),
                  "The BG box is its column's width at 16:9.");
            Check(Near(offset.x, 30 * box.height / 720) && Near(offset.y, -20 * box.height / 720),
                  "The chart's offset moves the BG at the box's scale.");
            const auto under = std::ranges::find_if(metadata.boxes, [&box](const auto &drawn) {
                return Near(drawn.first.x, box.x) && Near(drawn.first.y, box.y) && Near(drawn.first.height, box.height);
            });
            Check(under != metadata.boxes.end() && under->second.red + under->second.green + under->second.blue == 0,
                  "What a moved BG leaves uncovered is black, as on the play screen.");
            Check(std::ranges::none_of(metadata.images, [](const auto &image) { return image == "Chart BG.png"; }),
                  "The BG is not stretched over its box.");
            Check(std::ranges::none_of(metadata.labels, [](const auto &label) { return label == L"NO IMAGE"; }),
                  "A song with a BG shows it.");
        }
        // The widest screen: the box gives way to the path and the X, Y, Center rows under it.
        {
            RecordingCanvas widest;
            widest.areas.background = "Chart BG.png";
            widest.areas.body = {0, editor_layout::BodyTop, editor_layout::MaximumWidth, editor_layout::BodyHeight};
            state.Mode().DrawMetadata(widest, state, texts);
            Check(widest.covered.size() == 1, "The widest Metadata tab draws the BG.");
            const Rect box = widest.covered.front().box;
            constexpr float RowsUnderBox = 8 + 62 + 20 + 32;
            Check(Near(box.width / box.height, 16.0F / 9) && box.y + box.height + RowsUnderBox < editor_layout::BodyBottom,
                  "The rows under the BG box stay in the body at every width.");
        }
        RecordingCanvas empty;
        empty.areas.body = {0, editor_layout::BodyTop, 1280, editor_layout::BodyHeight};
        state.Mode().DrawMetadata(empty, state, texts);
        Check(empty.covered.empty() && std::ranges::count(empty.labels, std::wstring(L"NO IMAGE")) == 1,
              "A song without a BG shows its empty box.");
    }

    // Waits for the compile Preview started; false when none finishes within ten seconds.
    [[nodiscard]] bool AwaitPreviewPlay(EditorPreviewPlay &play)
    {
        for (int tries = 0; tries < 10'000; ++tries)
        {
            if (play.Collect())
                return true;
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        return false;
    }

    // A chart of `count` Don and Kat notes, eight to a 120 BPM measure (250 ms apart).
    [[nodiscard]] PatternDocument DenseChart(const std::size_t count)
    {
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 120;
        for (std::size_t i = 0; i < count; ++i)
            pattern.notes.push_back({{static_cast<std::int64_t>(i / 8), Rational{static_cast<int>(i % 8), 8}},
                                     static_cast<int>(1 + i % 2), 0, {}, {}, {}, i});
        return pattern;
    }

    // Fast seeking and zooming in Compose on a dense chart: how long the frames take, and how often each part redraws.
    // Printed for the PR (before/after); the checks only bound the redraw counts.
    void TimeComposeRedraws(const EngineServices &services, TextCatalog &texts, const BuiltInAssets &assets)
    {
        using Clock = std::chrono::steady_clock;
        using Part = EditorComposeTab::Part;
        const auto ms = [](const Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); };
        SkinSetSelection skin{assets};
        const UiFonts fonts{assets};
        const auto theme = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        constexpr std::size_t Notes = 3200;
        constexpr int Seeks = 1000, ZoomSteps = 200;
        // A BPM change and a NoteSpeed change at every measure, as an osu! import with many timing points has: the
        // Compose rows list and draw them on every redraw.
        auto pattern = DenseChart(Notes);
        EffectDocument effects;
        for (std::int64_t measure = 1; measure < static_cast<std::int64_t>(Notes / 8); ++measure)
        {
            pattern.timing.push_back({{measure, {}}, TimingDirectiveType::Bpm, measure % 2 == 0 ? 120.0 : 121.0});
            EffectCommand speed;
            speed.position = {measure, {}};
            speed.kind = MakeEffectKind(EffectCommandType::NoteSpeed);
            speed.beginValue = speed.endValue = measure % 2 == 0 ? 1.0 : 1.25;
            effects.commands.push_back(speed);
        }
        auto state = std::make_unique<EditorWorkspace>(skin, CreateEditorMode("Taiko"),
                                                       MakeEditorPtr(pattern, effects));
        state->Initialize();
        EditorTestScreen screen(services, texts, std::move(state), skin, *theme);
        screen.State().SelectTab(EditorTab::Compose);
        screen.Frame();
        const auto &compose = static_cast<const EditorComposeTab &>(screen.View().TabOf(EditorTab::Compose));
        const auto chartRedraws = [&compose] { return compose.Redraws(Part::Chart); };
        // Frames with nothing changed: what every frame costs without a redraw.
        {
            const auto begin = Clock::now();
            for (int frame = 0; frame < Seeks; ++frame)
                screen.Frame();
            std::cout << "Compose idle frames: " << Seeks << " frames " << ms(Clock::now() - begin) << " ms" << std::endl;
        }
        // A seek a frame through the chart (100 s at 120 BPM), as dragging or a held arrow key would.
        const auto seekThrough = [&](const char *view)
        {
            const auto before = chartRedraws();
            const auto begin = Clock::now();
            for (int seek = 0; seek < Seeks; ++seek)
            {
                Accept(screen.State().Seek(seek * 100.0));
                screen.Frame();
            }
            const double total = ms(Clock::now() - begin);
            std::cout << "Compose " << view << " seek stress: " << Seeks << " seeks " << total << " ms, chart redraws "
                      << chartRedraws() - before << std::endl;
            Check(chartRedraws() - before <= static_cast<std::size_t>(Seeks), "A seek draws the chart once at most.");
        };
        seekThrough("realtime");
        {
            const auto before = chartRedraws();
            const auto begin = Clock::now();
            for (int step = 0; step < ZoomSteps; ++step)
            {
                const auto &levels = EditorScoreState::SpacingLevels;
                Accept(screen.State().SetRealtimeZoom(levels[static_cast<std::size_t>(step) % levels.size()]));
                screen.Frame();
            }
            std::cout << "Compose realtime zoom stress: " << ZoomSteps << " steps " << ms(Clock::now() - begin)
                      << " ms, chart redraws " << chartRedraws() - before << std::endl;
        }
        screen.State().ShowView(ComposeView::Score);
        screen.Frame();
        seekThrough("score");
    }

    // Preview plays the document as play does (a session of the mode and its perfect play), compiled on the chart
    // workers: once at first, then once after edits stop for QuietTime, never while Live is off, and once at once when
    // Live is turned on. The session follows the editor's time: a jump sets it without effects, playing forward hands
    // each step on.
    void TestPreviewPlay(const BuiltInAssets &assets)
    {
        using namespace std::chrono_literals;
        SkinSetSelection skin{assets};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(DenseChart(4)));
        ChartLoadWorkers workers;
        EditorPreviewPlay play(workers);
        const auto mode = state.Mode().Id();
        auto now = EditorPreviewPlay::Clock::time_point{} + 1h;
        play.Watch(state, mode, now);
        Check(play.Compiles() == 1 && play.Compiling(), "The first document compiles at once.");
        Check(AwaitPreviewPlay(play) && play.Session() != nullptr, "The compile gives a session.");
        Check(play.Session()->PlayableNoteCount() == 4, "The session has the document's notes.");

        // A jump: the notes at 0, 250 and 500 ms are hit by 600 ms, with no step handed on.
        int handed = 0, pressed = 0;
        const auto count = [&](const GameplayNoteFeedback &feedback) {
            ++handed;
            pressed += feedback.keyPressed ? 1 : 0;
        };
        Check(play.MoveTo(RhythmTime{600'000}, false, count) && handed == 0, "A seek jumps without effects.");
        Check(play.Session()->Statistics().combo == 3, "The session stands where the perfect play is at 600 ms.");
        // Playing on to 800 ms hands on the hit at 750 ms and lights its key.
        Check(!play.MoveTo(RhythmTime{800'000}, true, count) && pressed == 1 && !play.Keys().pressed.Empty(),
              "Playing forward hands on each step and its key.");
        Check(play.Session()->Statistics().combo == 4, "Every note is hit by 800 ms.");
        // Playing, but the time went back (a seek while playing): a jump again, and the combo goes back with it.
        handed = 0;
        Check(play.MoveTo(RhythmTime{100'000}, true, count) && handed == 0 && play.Session()->Statistics().combo == 1,
              "A jump back while playing puts the session back without effects.");

        // Edits in a row (a drag, held keys) compile once, QuietTime after the last.
        for (int edit = 0; edit < 10; ++edit)
        {
            Accept(state.AddNote({1, Rational{edit, 10}}, 1));
            now += 10ms;
            play.Watch(state, mode, now);
        }
        Check(play.Compiles() == 1, "Edits that come one after another compile nothing yet.");
        play.Watch(state, mode, now + EditorPreviewPlay::QuietTime - 1ms);
        Check(play.Compiles() == 1, "Not before QuietTime has passed.");
        now += EditorPreviewPlay::QuietTime;
        play.Watch(state, mode, now);
        Check(play.Compiles() == 2, "The last edit compiles once QuietTime has passed.");
        // An edit while that compile runs waits for it; the play shown stays until the new one is taken.
        Accept(state.AddNote({2, {}}, 2));
        now += EditorPreviewPlay::QuietTime;
        play.Watch(state, mode, now);
        Check(play.Compiles() == 2 && play.Session()->PlayableNoteCount() == 4,
              "A compile under way finishes first and the old play stays shown.");
        Check(AwaitPreviewPlay(play) && play.Session()->PlayableNoteCount() == 14, "The new play has the ten notes.");
        play.Watch(state, mode, now + EditorPreviewPlay::QuietTime);
        Check(play.Compiles() == 3, "The edit made during the compile compiles after it.");
        Check(AwaitPreviewPlay(play) && play.Session()->PlayableNoteCount() == 15, "And shows the last note.");
        play.Watch(state, mode, now + 1h);
        Check(play.Compiles() == 3, "An unchanged document never compiles again.");

        // Live off: edits compile nothing however long they wait. On again: one compile at once.
        play.SetLive(false);
        for (int edit = 0; edit < 5; ++edit)
        {
            Accept(state.AddNote({3, Rational{edit, 5}}, 1));
            now += EditorPreviewPlay::QuietTime * 2;
            play.Watch(state, mode, now);
        }
        Check(play.Compiles() == 3 && play.Session()->PlayableNoteCount() == 15,
              "With Live off edits compile nothing and the shown play stays.");
        play.SetLive(true);
        play.Watch(state, mode, now);
        Check(play.Compiles() == 4, "Turning Live on compiles once at once.");
        Check(AwaitPreviewPlay(play) && play.Session()->PlayableNoteCount() == 20, "With every note edited meanwhile.");
        play.SetLive(true);
        play.Watch(state, mode, now + 1h);
        Check(play.Compiles() == 4, "Live already on compiles nothing more.");
        // An empty chart plays: no notes, no steps.
        Accept(state.Replace(DenseChart(0), {}));
        play.Watch(state, mode, now + 2h);
        play.Watch(state, mode, now + 2h + EditorPreviewPlay::QuietTime);
        Check(AwaitPreviewPlay(play) && play.Session() != nullptr && play.Session()->PlayableNoteCount() == 0,
              "An empty chart shows an empty play.");
        static_cast<void>(play.MoveTo(RhythmTime{1'000'000}, false, count));
        play.Reset();
        Check(play.Session() == nullptr && !play.Compiling(), "Reset drops the play.");
        std::cout << "Preview play: first compile, quiet edits, Live off/on, seeks and steps passed." << std::endl;
    }

    // Realtime's edit area (EDIT-01.17, EDIT-01.19): a press lands where the note is then drawn; edits one after
    // another (W Don, a press, Kat over it, Undo, a long note's first press, another tool); a Q range, Ctrl adding and
    // taking out a note, then copy, paste and delete; the span the ruler frames is the area's edges on the lane's axis.
    // Stress: a chart of 20000 notes at the narrowest spacing, the cursor moved first note ↔ last note 1000 times, a draw
    // each time; only the notes in view are drawn.
    void TestRealtimeEditArea(const BuiltInAssets &assets, const TestCatalogs &catalogs)
    {
        using Clock = std::chrono::steady_clock;
        const auto ms = [](const Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); };
        PatternDocument pattern;
        pattern.baseBpm = 120;
        SkinSetSelection skin{assets};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(pattern));
        state.ShowView(ComposeView::Realtime);
        RecordingCanvas lane;
        const auto draw = [&] {
            for (auto *rects : {&lane.rectangles, &lane.imageRectangles})
                rects->clear();
            lane.rectangleColors.clear();
            lane.boxes.clear();
            lane.images.clear();
            lane.turned.clear();
            lane.labels.clear();
            state.Mode().DrawChart(lane, state, catalogs.Get(Language::English));
        };
        // At the default 50% a whole note spans half WholeNotePixels.
        const auto xAt = [](const Rational beat) { return JudgeX + WholeNotePixels * .5F * static_cast<float>(beat.Value()); };
        const auto noteImageAt = [&](const float x) {
            return std::ranges::any_of(lane.imageRectangles, [x](const Rect &r) {
                return std::abs(r.x + r.width * .5F - x) < .5F && std::abs(r.y + r.height * .5F - LaneY) < .5F &&
                       Near(r.width, NormalHead);
            });
        };
        // Read again each time: an edit can replace the document's notes.
        const auto notes = [&state]() -> const auto & { return state.Document().Notes(); };
        auto &mode = static_cast<TaikoEditorMode &>(state.Mode());

        // W 1 (Don), a press: the note is drawn where the press was.
        state.SelectTool(1);
        draw();
        Accept(mode.EditScore(state, {xAt({1, 4}), LaneY}, false));
        draw();
        Check(notes().size() == 1 && notes().front().note.keyType == 1, "A press with W 1 places one Don.");
        Check(notes().front().note.position == MusicalPosition{0, {1, 4}}, "The Don is at the pressed beat (1/4).");
        Check(noteImageAt(xAt({1, 4})), "The Don is drawn where the press was.");
        // Kat over it replaces it; Undo brings the Don back.
        state.SelectTool(2);
        Accept(mode.EditScore(state, {xAt({1, 4}), LaneY}, false));
        Check(notes().size() == 1 && notes().front().note.keyType == 2, "Kat on the same place replaces the Don.");
        state.Undo();
        draw();
        Check(notes().size() == 1 && notes().front().note.keyType == 1 && noteImageAt(xAt({1, 4})),
              "Undo brings the Don back where it was.");
        // A press at the area's right edge places the note of the last grid position there, and that note is drawn
        // (cut by the area's clip on screen) and can be erased by the same press.
        const float edge = Places.centre.x + Places.centre.width - 2;
        Accept(mode.EditScore(state, {edge, LaneY}, false));
        draw();
        Check(notes().size() == 2, "A press at the right edge places a note.");
        const auto atEdge = std::ranges::max_element(notes(), {}, [](const auto &n) { return n.note.position; });
        const float edgeX = xAt(atEdge->note.position.fraction + Rational{atEdge->note.position.measure, 1});
        Check(edgeX <= edge + .01F && edgeX > edge - NormalHead * .5F && noteImageAt(edgeX),
              "The note placed at the edge is drawn there, partly past the edge.");
        Accept(mode.EditScore(state, {edge, LaneY}, true));
        Check(notes().size() == 1, "The same press erases it.");
        draw();
        // A long note's first press waits; another tool cancels it and places nothing.
        state.SelectTool(11);
        Accept(mode.EditScore(state, {xAt({1, 2}), LaneY}, false));
        Check(mode.HasPendingPlacement() && notes().size() == 1, "A long note's first press waits for its end.");
        state.SelectTool(1);
        Check(!mode.HasPendingPlacement() && notes().size() == 1, "Another tool cancels the long note.");

        // Q: a range from 0 to just past 1/2 takes the notes at 1/4 and 1/2; Ctrl adds 3/4 and takes 1/4 out.
        Accept(state.AddNote({0, {1, 2}}, 2));
        Accept(state.AddNote({0, {3, 4}}, 1));
        state.SelectTool(SelectToolId);
        draw();
        Check(mode.BeginScoreSelection(state, {xAt({}), LaneY}), "Q starts a range on the lane.");
        Check(mode.UpdateScoreSelection(state, {xAt({5, 8}), LaneY}, true), "The release ends the range.");
        const auto selectedAt = [&](const MusicalPosition at) {
            return std::ranges::any_of(state.SelectedNoteIds(), [&](const std::size_t id) {
                const auto note = state.Document().FindNote(id);
                return note.has_value() && note->head.note.position == at;
            });
        };
        Check(state.SelectedNoteIds().size() == 2 && selectedAt({0, {1, 4}}) && selectedAt({0, {1, 2}}),
              "The range takes the notes at 1/4 and 1/2.");
        draw();
        Check(mode.ToggleScoreNote(state, {xAt({3, 4}), LaneY}) && selectedAt({0, {3, 4}}), "Ctrl adds the note at 3/4.");
        draw();
        Check(mode.ToggleScoreNote(state, {xAt({1, 4}), LaneY}) && !selectedAt({0, {1, 4}}) &&
                  state.SelectedNoteIds().size() == 2,
              "Ctrl takes the note at 1/4 out.");
        Accept(state.CopySelection());
        Accept(state.Seek(state.Document().Timeline().Compile({2, {}}).count() / 1000.0));
        Check(!state.PasteSelection(false) && notes().size() == 5, "The two copied notes paste at measure 3.");
        state.SelectNoteRange({2, {}}, {3, {}});
        Accept(state.DeleteSelection());
        Check(notes().size() == 3, "Delete takes the pasted notes away.");

        // The span the ruler frames: the area's edges on the lane's axis, the current time on the judgement line.
        Accept(state.Seek(0));
        const EditorModeAreas areas;
        const auto shown = mode.ShownTimeRange(state, areas);
        const double perSecond = WholeNotePixels * .5 * 120 / 240; // pixels a second: half a whole note a second
        Check(shown.has_value() && std::abs(shown->first.count() / 1e6 + (JudgeX - areas.edit.x) / perSecond) < 1e-3 &&
                  std::abs((shown->second - shown->first).count() / 1e6 - areas.edit.width / perSecond) < 1e-3,
              "The shown span is the area's edges on the lane's axis.");

        // A negative delay's cut shows on the lane as on the time axis: the wash across the band, hatching in it and
        // the red ends (editor_cut_marks).
        PatternDocument cut;
        cut.baseBpm = 120;
        cut.timing.push_back({{1, {}}, TimingDirectiveType::DelayMilliseconds, -400});
        Accept(state.Replace(cut, {}));
        Accept(state.Seek(1800));
        draw();
        const auto colored = [&](const Color colour) {
            return std::ranges::count_if(lane.boxes, [&](const auto &box) {
                const auto &[r, c] = box;
                const bool inBand = r.y >= NotesTop - .01F && r.y + r.height <= NotesTop + NotesHeight + .01F;
                return inBand && c.red == colour.red && c.alpha == colour.alpha;
            });
        };
        const bool washed = std::ranges::any_of(lane.boxes, [](const auto &box) {
            const auto &[r, c] = box;
            const bool acrossBand = r.y == NotesTop && r.height == NotesHeight;
            return c.alpha == editor_cut_marks::Wash.alpha && acrossBand &&
                   std::abs(r.width - 400 * WholeNotePixels * .5F / 2000) < .5F;
        });
        Check(washed && colored(editor_cut_marks::Hatch) > 10 && colored(editor_cut_marks::Edge) == 2,
              "A cut shows on the lane: the wash across the band, its hatching and its two ends.");

        // The labels over the band never run into each other: at 1920 BPM and 25% spacing the bar lines stand 15 apart,
        // and a roll in each measure has a caption far longer than that; each row draws only the labels with room.
        PatternDocument crowded;
        crowded.baseBpm = 120;
        crowded.timing.push_back({{0, {}}, TimingDirectiveType::Bpm, 1920});
        for (std::int64_t measure = 2; measure < 42; ++measure)
        {
            const int roll = static_cast<int>(TaikoNoteType::Roll);
            crowded.notes.push_back({.position = {measure, {}}, .keyType = roll, .actionType = 1,
                                     .sourceOrder = crowded.notes.size()});
            crowded.notes.push_back({.position = {measure, {1, 2}}, .keyType = roll, .actionType = 2,
                                     .sourceOrder = crowded.notes.size()});
        }
        Accept(state.Replace(crowded, {}));
        Accept(state.SetRealtimeZoom(.25));
        Accept(state.Seek(0));
        lane.written.clear();
        draw();
        std::size_t numberLabels = 0, captionLabels = 0;
        for (const float rowY : {NotesTop - taiko_editor_layout::RealtimeCaptionHeight * 2,
                                 NotesTop - taiko_editor_layout::RealtimeCaptionHeight})
        {
            float free = -1e9F;
            bool apart = true;
            std::size_t count = 0;
            for (const auto &label : lane.written)
            {
                if (std::abs(label.rect.y - rowY) > .01F)
                    continue;
                apart = apart && label.rect.x >= free;
                free = label.rect.x + EstimateTextWidth(label.text, label.size);
                ++count;
            }
            Check(apart, "The labels of a row over the band never run into each other.");
            (rowY < NotesTop - taiko_editor_layout::RealtimeCaptionHeight ? numberLabels : captionLabels) = count;
        }
        Check(numberLabels > 1 && captionLabels > 1, "Each row still shows labels.");
        Accept(state.SetRealtimeZoom(.5));

        // Stress: the most notes in view (8 a 120 BPM measure, spacing 25%), the cursor first note ↔ last note.
        constexpr std::size_t Notes = 20000;
        constexpr int Moves = 1000;
        Accept(state.Replace(DenseChart(Notes), {}));
        Accept(state.SetRealtimeZoom(EditorScoreState::SpacingLevels.front()));
        const double first = 0, last = static_cast<double>(Notes - 1) * 250;
        double total = 0, worst = 0;
        std::size_t mostDrawn = 0;
        for (int move = 0; move < Moves; ++move)
        {
            Accept(state.Seek(move % 2 == 0 ? last : first));
            const auto begin = Clock::now();
            draw();
            const double took = ms(Clock::now() - begin);
            total += took;
            worst = std::max(worst, took);
            mostDrawn = std::max(mostDrawn, lane.imageRectangles.size());
        }
        Check(mostDrawn > 0 && mostDrawn < 200, "Only the notes in view are drawn.");
        std::cout << std::format("Realtime edit area: press = drawn, Kat over Don, Undo, long note cancelled, Q range, "
                                 "Ctrl add/remove, copy/paste/delete, shown span, cut hatching passed; {} notes, {} "
                                 "first/last moves "
                                 "{:.3f} ms a draw (worst {:.3f}), at most {} images.",
                                 Notes, Moves, total / Moves, worst, mostDrawn)
                  << std::endl;
    }

    // The Preview view (EDIT-01.16): only it makes Preview's play again. Ten edits in Realtime compile nothing; going to
    // Preview compiles once, an edit while it shows once more, nothing with Live off. Its tools are off: a press on its
    // lane places nothing and tool keys do nothing. Stress: 1000 view changes (Realtime, Score, Preview in turn) compile
    // nothing more for an unchanged document.
    void TestPreviewView(const EngineServices &services, TextCatalog &texts, const BuiltInAssets &assets)
    {
        using namespace std::chrono_literals;
        using Clock = std::chrono::steady_clock;
        const auto ms = [](const Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); };
        SkinSetSelection skin{assets};
        const UiFonts fonts{assets};
        const auto theme = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        constexpr std::size_t Notes = 16;
        auto state = std::make_unique<EditorWorkspace>(skin, CreateEditorMode("Taiko"), MakeEditorPtr(DenseChart(Notes)));
        state->Initialize();
        EditorTestScreen screen(services, texts, std::move(state), skin, *theme);
        auto &workspace = screen.State();
        workspace.SelectTab(EditorTab::Compose);
        screen.Frame();
        const auto &compose = static_cast<const EditorComposeTab &>(screen.View().TabOf(EditorTab::Compose));
        const auto &play = compose.Preview().Play();
        // Long enough for QuietTime and the worker; the frames take the finished play.
        const auto settle = [&] {
            for (int frame = 0; frame < static_cast<int>(EditorPreviewPlay::QuietTime / 1ms) + 20; ++frame)
            {
                screen.Frame();
                std::this_thread::sleep_for(1ms);
            }
            for (int frame = 0; frame < 2000 && play.Compiling(); ++frame)
            {
                screen.Frame();
                std::this_thread::sleep_for(1ms);
            }
        };
        const auto notes = [&] { return workspace.Document().Notes().size(); };
        Check(workspace.Score().View() == ComposeView::Realtime && !compose.Preview().Visible(),
              "Compose opens on Realtime, which does not show Preview.");
        settle();
        Check(play.Compiles() == 0, "Realtime makes no play.");
        for (int edit = 0; edit < 10; ++edit)
        {
            Accept(workspace.AddNote({40, Rational{edit, 10}}, 1));
            settle();
        }
        Check(play.Compiles() == 0 && notes() == Notes + 10, "Ten edits in Realtime compile nothing.");

        workspace.ShowView(ComposeView::Preview);
        settle();
        Check(compose.Preview().Visible() && play.Compiles() == 1, "Going to Preview compiles once.");
        Check(play.Session() != nullptr && play.Session()->PlayableNoteCount() == Notes + 10,
              "The play has every edit made in Realtime.");
        Accept(workspace.AddNote({41, {}}, 2));
        settle();
        Check(play.Compiles() == 2 && play.Session()->PlayableNoteCount() == Notes + 11,
              "An edit while Preview shows compiles once more.");
        screen.View().SetPreviewLive(false);
        Accept(workspace.AddNote({41, {1, 2}}, 1));
        settle();
        Check(play.Compiles() == 2, "With Live off, an edit in Preview compiles nothing.");
        screen.View().SetPreviewLive(true);
        settle();
        Check(play.Compiles() == 3 && play.Session()->PlayableNoteCount() == Notes + 12, "Live on compiles once.");

        // Preview's tools are off: a press on its lane and a tool key change nothing; Realtime takes both.
        auto &mode = static_cast<TaikoEditorMode &>(workspace.Mode());
        // Past the chart's notes, so the press neither lands on nor replaces one.
        Accept(workspace.Seek(60'000));
        workspace.SelectTool(1);
        screen.Frame();
        const Rect lane = screen.View().Places().centre;
        const int laneX = static_cast<int>(lane.x + lane.width * .75F), laneY = static_cast<int>(lane.y + lane.height * .5F);
        const std::size_t before = notes();
        screen.PressAt(laneX, laneY);
        Check(notes() == before, "A press on Preview's lane places nothing.");
        screen.Key('Q');
        Check(mode.CurrentTool() == 1, "A tool key does nothing in Preview.");
        workspace.ShowView(ComposeView::Realtime);
        screen.Frame();
        screen.PressAt(laneX, laneY);
        Check(notes() == before + 1, "The same press in Realtime places a note.");
        screen.Key('Q');
        Check(mode.CurrentTool() == SelectToolId, "A tool key chooses a tool in Realtime.");
        settle();
        Check(play.Compiles() == 3 && !compose.Preview().Visible(), "Back in Realtime, the edit compiles nothing.");

        // Stress: the views in turn, a frame each; the document changed once (above), so one compile at the first
        // Preview and none after.
        constexpr int Changes = 1000;
        const auto begin = Clock::now();
        for (int change = 0; change < Changes; ++change)
        {
            const auto view = static_cast<ComposeView>(change % static_cast<int>(ComposeViewCount));
            workspace.ShowView(view);
            screen.Frame();
            Check(compose.Preview().Visible() == (view == ComposeView::Preview), "Only Preview shows the play.");
        }
        const double total = ms(Clock::now() - begin);
        workspace.ShowView(ComposeView::Preview);
        settle();
        Check(play.Compiles() == 4 && play.Session()->PlayableNoteCount() == Notes + 13,
              "1000 view changes compile once for the one edit and nothing more.");
        std::cout << std::format("Preview view: Realtime edits compile 0, Preview 1, watched edit 1, Live off 0, tools off; "
                                 "{} view changes {:.1f} ms ({:.3f} ms each) passed.",
                                 Changes, total, total / Changes)
                  << std::endl;
    }

    // Short stress: Preview's compile time, the frame it lands in and the frame of an edit that does not compile, for
    // charts of 800 and 3200 notes, and a seek across the whole chart. The compile runs on a worker; the frame pays for
    // copying the document (Watch) and showing the new session (Collect, Bind, Update).
    void TimePreviewRebuild(TextCatalog &texts, const BuiltInAssets &assets)
    {
        // A renderer that gives every image a size, so the gear is made and its nodes are timed too.
        IconRenderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        using namespace std::chrono_literals;
        using Clock = std::chrono::steady_clock;
        const auto ms = [](const Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); };
        SkinSetSelection skin{assets};
        const UiFonts fonts{assets};
        for (const std::size_t notes : {800U, 3200U})
        {
            EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(DenseChart(notes)));
            Visual2DCanvas canvas{{1280, 720}};
            auto &parent = canvas.CreateNode(Anchor::Center, "Editor");
            ChartLoadWorkers workers;
            EditorPreviewPane pane{skin, fonts, workers};
            pane.Initialize(visuals, texts, canvas, parent, 1);
            pane.Place({-352, -180, 704, 360}, {-320, -180, 640, 360}, 1);
            Check(FindNamedNode(pane.Screen(), "ScrollGear") != nullptr, "Preview shows the play screen's gear.");
            const EditorPreviewLook look{};
            constexpr int Edits = 20;
            double watch = 0, compile = 0, landing = 0, drag = 0, worstLanding = 0;
            pane.Update(state, "Taiko", look, false, 0);
            Check(AwaitPreviewPlay(pane.Play()), "The first compile finishes.");
            for (int edit = 0; edit < Edits; ++edit)
            {
                Accept(state.AddNote({static_cast<std::int64_t>(notes / 8 + 1), Rational{edit, Edits}}, 1));
                auto begin = Clock::now();
                pane.Update(state, "Taiko", look, false, 1.0 / 60);
                drag += ms(Clock::now() - begin);
                std::this_thread::sleep_for(EditorPreviewPlay::QuietTime);
                begin = Clock::now();
                pane.Play().Watch(state, "Taiko", EditorPreviewPlay::Clock::now());
                watch += ms(Clock::now() - begin);
                const auto compiling = Clock::now();
                while (pane.Play().Compiling())
                {
                    // Lands in the frame that takes it: Collect, Bind and the gear's update.
                    begin = Clock::now();
                    pane.Update(state, "Taiko", look, false, 1.0 / 60);
                    const double frame = ms(Clock::now() - begin);
                    if (!pane.Play().Compiling())
                    {
                        landing += frame;
                        worstLanding = std::max(worstLanding, frame);
                    }
                    std::this_thread::sleep_for(1ms);
                }
                compile += ms(Clock::now() - compiling);
                Check(pane.Play().Session() != nullptr &&
                          pane.Play().Session()->PlayableNoteCount() == notes + static_cast<std::size_t>(edit) + 1,
                      "Each edit's play lands.");
            }
            // A seek from the end to the start and back plays every step again.
            const auto end = RhythmTime{static_cast<RhythmTime::rep>(notes) * 250'000};
            auto begin = Clock::now();
            static_cast<void>(pane.Play().MoveTo(end, false, [](const GameplayNoteFeedback &) {}));
            static_cast<void>(pane.Play().MoveTo({}, false, [](const GameplayNoteFeedback &) {}));
            static_cast<void>(pane.Play().MoveTo(end, false, [](const GameplayNoteFeedback &) {}));
            const double seek = ms(Clock::now() - begin) / 3;
            // At a note's time the gear shows the lane's notes and the combo of the notes hit.
            static_cast<void>(pane.Play().MoveTo({}, false, [](const GameplayNoteFeedback &) {}));
            Accept(state.Seek(1000));
            pane.Update(state, "Taiko", look, false, 1.0 / 60);
            Check(FindNamedNode(pane.Screen(), "Lane.Notes") != nullptr &&
                      !FindNamedNode(pane.Screen(), "Lane.Notes")->Children().empty(),
                  "The gear shows the notes coming.");
            Check(pane.Play().Session()->Statistics().combo == 5, "The notes up to 1 s are hit (0 to 1000 ms).");
            std::cout << std::format("Preview rebuild, {} notes: compile {:.2f} ms (worker, with the wait), frame of an "
                                     "edit {:.3f} ms, Watch copy {:.3f} ms, landing frame {:.3f} ms (worst {:.3f}), "
                                     "seek across the chart {:.2f} ms.",
                                     notes, compile / Edits, drag / Edits, watch / Edits, landing / Edits,
                                     worstLanding, seek)
                      << std::endl;
            pane.Shutdown();
            Check(FindNamedNode(parent, "ScrollGear") == nullptr, "Shutdown removes the gear's nodes.");
        }
    }

    // The inspector edits a long note's type and count, and both views show them.
    void TestInspectorAcrossViews(const BuiltInAssets &assets, const TestCatalogs &catalogs)
    {
        SkinSetSelection skin{assets};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"),
                              MakeEditorPtr(PatternDocument{}));
        Accept(state.AddNote({0, {}}, 15, MusicalPosition{0, {1, 2}}, {"HitCount=4", "Custom=keep"}));
        const auto id = state.Document().Notes().front().note.sourceOrder;
        TaikoEditorNoteInspector inspector;
        inspector.Select(state.Document(), id + 1);
        inspector.Form().tool = 16;
        inspector.Form().hitCount = "6";
        Accept(inspector.Apply(state));
        Check(state.Document().FindNote(id)->head.note.keyType == 16 &&
                  state.Document().FindNote(id)->tail->note.keyType == 16 &&
                  state.Document().FindNote(id)->head.note.extraData ==
                      std::vector<std::string>{"Custom=keep", "HitCount=6"},
              "The inspector must update the paired type/count and preserve unrelated options.");
        state.ShowView(ComposeView::Score);
        state.SelectTool(0);
        RecordingCanvas score;
        state.Mode().DrawChart(score, state, catalogs.Get(Language::Korean));
        Accept(state.Mode().EditScore(state, {ScoreLeft, ScoreY}, false));
        score.labels.clear();
        state.Mode().DrawChart(score, state, catalogs.Get(Language::Korean));
        RecordingForm panel;
        state.Mode().ShowNotePanel(panel, state, catalogs.Get(Language::Korean));
        Check(panel.Shows(Name(16, TaikoEditor(catalogs.Get(Language::Korean)).toolVariants)),
              "Selecting a note must expose the note panel.");
        state.ShowView(ComposeView::Realtime);
        score.images.clear();
        state.Mode().DrawChart(score, state, catalogs.Get(Language::Korean));
        Check(std::ranges::any_of(score.images, [](const auto &path) { return path.filename() == L"DengDeng.png"; }),
              "The realtime lane must draw the focus-note skin sprite.");
        Check(std::ranges::any_of(score.labels,
                                  [](const auto &label) { return label.find(L"6 hits") != std::wstring::npos; }),
              "A long-note head must show its required hit count in both views.");
        inspector.Form().hitCount = "0";
        const auto revision = state.Document().Revision();
        const bool rejected = inspector.Apply(state).has_value();
        Check(rejected && state.Document().Revision() == revision,
              "Invalid inspector edits must preserve the document.");
    }

    // A balloon is red like a Don note in every view, which all read one colour table; a roll and a DengDeng are gold
    // and a buzz takes the colour of its drum side.
    void TestBalloonColors(const BuiltInAssets &assets, const TestCatalogs &catalogs)
    {
        using namespace taiko_note_look;
        const auto same = [](const Color a, const Color b)
        { return std::array{a.red, a.green, a.blue, a.alpha} == std::array{b.red, b.green, b.blue, b.alpha}; };
        constexpr int roll = static_cast<int>(TaikoNoteType::Roll), balloon = static_cast<int>(TaikoNoteType::Balloon),
                      dengDeng = static_cast<int>(TaikoNoteType::DengDeng), buzz = static_cast<int>(TaikoNoteType::Buzz);
        constexpr int don = static_cast<int>(TaikoNoteType::Don), kat = static_cast<int>(TaikoNoteType::Kat);
        Check(same(ColorOf(balloon), ColorOf(don)) && !same(ColorOf(balloon), ColorOf(roll)), "A balloon is Don red.");
        Check(same(ColorOf(dengDeng), ColorOf(roll)), "A DengDeng is the roll gold.");
        Check(same(ColorOf(buzz), ColorOf(don)) && same(ColorOf(KatBuzzTool), ColorOf(kat)),
              "A buzz takes its drum side's colour.");
        // Every tool draws in the colour play gives its note (ModePresentation), read from that one table.
        for (const auto &tool : Tools)
        {
            const auto played = TaikoVisual(tool.note, tool.buzzAction);
            Check(LookOf(tool.id).kind == played, "An editor tool must look like the note play makes.");
            Check(same(ColorOf(tool.id), NoteColor("Taiko", played)), "An editor tool must take play's note colour.");
        }
        // Drawn: a lone long note of each kind in the Realtime lane makes one wide body of its colour.
        SkinSetSelection skin{assets};
        const auto bodyColor = [&](const int keyType)
        {
            PatternDocument pattern;
            pattern.baseBpm = 120;
            pattern.notes = {{{0, {1, 16}}, keyType, 1}, {{0, {5, 16}}, keyType, 2}};
            EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(pattern));
            state.ShowView(ComposeView::Realtime);
            Accept(state.Seek(0));
            RecordingCanvas canvas;
            state.Mode().DrawChart(canvas, state, catalogs.Get(Language::English));
            // The body is the skin's long-note body, tinted with the note's colour (TaikoEditorMode::LongNoteParts).
            std::optional<Color> body;
            for (const auto &part : canvas.turned)
                if (part.path.filename() == L"LNBody.png" && part.rect.width >= 50)
                    body = part.color;
            return body;
        };
        const auto rollBody = bodyColor(roll), balloonBody = bodyColor(balloon), dengDengBody = bodyColor(dengDeng);
        if (!rollBody || !balloonBody || !dengDengBody)
            throw std::runtime_error("A Realtime long note must draw a body.");
        Check(same(*rollBody, ColorOf(roll)) && same(*balloonBody, ColorOf(don)) && same(*dengDengBody, ColorOf(roll)),
              "A balloon's Realtime body is red; a roll's and a DengDeng's stay gold.");
    }

    // The tool icons: a balloon and a DengDeng are the skin's pictures (Editor/ToolBalloon.png, ToolDengDeng.png),
    // a Tick Roll's head carries a white dot, and every other tool keeps its plain note. Each icon shows twice: on the
    // button of its group and in the group's variants.
    void TestToolIcons(const BuiltInAssets &assets, const TestCatalogs &catalogs)
    {
        constexpr float NoteRadius = 10, PictureSide = NoteRadius * 2.8F, SmallDot = NoteRadius * .6F,
                        BigDot = NoteRadius * 1.4F * .6F, Tolerance = .01F;
        struct Icons
        {
            int balloons{}, dengDengs{}, squares{}, smallDots{}, bigDots{}, inGameArt{};
        };
        SkinSetSelection skin{assets};
        const auto isSquare = [](const Rect &rect, const float side)
        { return std::abs(rect.width - side) < Tolerance && std::abs(rect.height - side) < Tolerance; };
        const auto drawn = [&](const TaikoNoteType type)
        {
            PatternDocument pattern;
            pattern.baseBpm = 120;
            EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(pattern));
            state.SelectTool(static_cast<int>(type));
            RecordingCanvas canvas;
            state.Mode().DrawTools(canvas, state, catalogs.Get(Language::English));
            Icons icons;
            for (std::size_t i = 0; i < canvas.images.size(); ++i)
            {
                const auto name = canvas.images[i].filename();
                const auto &rect = canvas.imageRectangles[i];
                icons.balloons += name == L"ToolBalloon.png";
                icons.dengDengs += name == L"ToolDengDeng.png";
                icons.inGameArt += name == L"Balloon.png" || name == L"DengDeng.png";
                const bool picture = name == L"ToolBalloon.png" || name == L"ToolDengDeng.png";
                icons.squares += picture && isSquare(rect, PictureSide);
            }
            for (const auto &[rect, color] : canvas.boxes)
            {
                const bool white = color.red == 1 && color.green == 1 && color.blue == 1;
                icons.smallDots += white && isSquare(rect, SmallDot);
                icons.bigDots += white && isSquare(rect, BigDot);
            }
            return icons;
        };
        const auto balloon = drawn(TaikoNoteType::Balloon);
        Check(balloon.balloons == 2 && balloon.dengDengs == 1, "A balloon and a DengDeng draw their tool pictures.");
        Check(balloon.squares == 3 && balloon.inGameArt == 0, "The tool pictures are square and replace the play art.");
        const auto dengDeng = drawn(TaikoNoteType::DengDeng);
        Check(dengDeng.balloons == 1 && dengDeng.dengDengs == 2, "The DengDeng button shows its picture.");
        const auto tickRoll = drawn(TaikoNoteType::TickRoll);
        Check(tickRoll.smallDots == 2 && tickRoll.bigDots == 1,
              "A Tick Roll's head, on its button and in the variants, carries a white dot; a big one a bigger dot.");
        Check(tickRoll.balloons == 1 && tickRoll.dengDengs == 0,
              "With another group chosen, the balloon button alone still shows its picture.");
        const auto roll = drawn(TaikoNoteType::Roll);
        Check(roll.smallDots == 1 && roll.bigDots == 1, "A Roll's button has no dot; the Tick Roll variants have.");
        const auto buzz = drawn(TaikoNoteType::Buzz);
        Check(buzz.smallDots == 0 && buzz.bigDots == 0, "A buzz is a diamond tick, not a dot.");
    }

    // The note Inspector (TaikoEditorNotePanel), on a form as the Compose tab lends it: the chart's counts with nothing
    // selected; one note's values, whose typing shows its times at once and turns Revert and Apply on, Enter or Apply
    // writing it and Revert putting it back; − + and ↑ ↓ stepping the hits within 1..1024 and Auto handing them
    // back to the length; a refused Apply keeping the draft; another note dropping it; several notes' counts.
    // Short stress: 500 selections declare the rows only when their kind changes.
    void TestNotePanel(const BuiltInAssets &assets, const TestCatalogs &catalogs)
    {
        PatternDocument pattern;
        pattern.baseBpm = 120;
        pattern.notes = {{{0, {}}, 1, 0}, {{0, {1, 4}}, 2, 0}, {{1, {}}, 11, 1}, {{1, {1, 2}}, 11, 2}};
        SkinSetSelection skin{assets};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(pattern));
        const auto &texts = catalogs.Get(Language::English);
        const auto text = TaikoEditor(texts);
        RecordingForm form;
        const auto show = [&] { state.Mode().ShowNotePanel(form, state, texts); };
        const auto count = [&](const std::size_t variant) {
            const auto name = std::ranges::find(form.items, text.toolVariants[variant], &RecordingForm::Item::text);
            Check(name != form.items.end(), "Every kind has a count.");
            return std::next(name)->text;
        };
        // The chart: three notes (a roll is one), by kind, its length and Base BPM.
        show();
        const auto counts = [&] { return std::array{count(0), count(1), count(5), count(2)}; };
        using Counts = std::array<std::wstring, 4>;
        Check(form.Shows(L"3") && counts() == Counts{L"1", L"1", L"1", L"0"},
              "With nothing selected the Inspector counts the chart's notes by kind.");
        Check(form.Shows(L"120") && form.Shows(texts.Get("MusicSelect.durationLabel")),
              "The chart's length and BPM show.");
        // The counts follow every kind of note edit: a Don and a Roll added, undone, redone and a note deleted.
        const auto countsAre = [&](const Counts &expected, const char *message) {
            show();
            Check(counts() == expected, message);
        };
        state.SelectTool(1);
        Accept(state.PlaceNote({2, {}}));
        countsAre({L"2", L"1", L"1", L"0"}, "An added Don is counted.");
        state.SelectTool(11);
        Accept(state.PlaceNote({5, {}}));
        Accept(state.PlaceNote({5, {1, 2}}));
        countsAre({L"2", L"1", L"2", L"0"}, "An added Roll is counted once, its tail not.");
        state.Undo();
        countsAre({L"2", L"1", L"1", L"0"}, "Undo takes the Roll off the count.");
        state.Redo();
        countsAre({L"2", L"1", L"2", L"0"}, "Redo counts the Roll again.");
        state.Undo();
        state.Undo();
        countsAre({L"1", L"1", L"1", L"0"}, "Undone, the counts are the first ones.");
        const std::array deleted{state.Document().Pattern().notes.front().sourceOrder};
        state.SelectNotes(deleted);
        Accept(state.DeleteSelection());
        state.SelectNotes({});
        countsAre({L"0", L"1", L"1", L"0"}, "A deleted note leaves the count.");
        state.Undo();
        state.SelectNotes({});
        countsAre({L"1", L"1", L"1", L"0"}, "Its undo counts it again.");

        // The roll: its kinds, positions and times; nothing to revert or apply yet.
        const auto ids = [&](const std::size_t index) { return state.Document().Pattern().notes[index].sourceOrder; };
        const std::array roll{ids(2)};
        state.SelectNotes(roll);
        show();
        const std::size_t declared = form.resets;
        auto &apply = form.With(std::wstring(texts.Get("Editor.applyRow")));
        auto &revert = form.With(std::wstring(texts.Get("Editor.revert")));
        Check(form.Shows(text.toolVariants[5]) && !apply.enabled && !revert.enabled,
              "A note shows its kind; Revert and Apply wait for a change.");
        auto fields = form.Fields();
        const auto typed = [&fields](const std::size_t index) { return fields[index]->typed; };
        Check(fields.size() == 6 &&
                  std::array{typed(0), typed(1), typed(3)} == std::array<std::string, 3>{"2", "0/1", "1/2"},
              "The roll's start and end show one-based measures and whole-note fractions.");
        // Typing shows the time at once and turns the buttons on, before anything is committed.
        form.Type(*fields[1], "1/4");
        Check(form.Shows(L"2500.000 ms") && apply.enabled && revert.enabled, "Typing shows the time and the buttons.");
        Check(state.Document().FindNote(ids(2))->head.note.position == MusicalPosition{1, {}},
              "Typing writes nothing.");
        // Enter commits the field and applies the draft.
        form.Enter(*fields[1]);
        Check(state.Document().FindNote(ids(2))->head.note.position == MusicalPosition{1, {1, 4}},
              "Enter applies the typed start.");
        show();
        Check(form.resets == declared && !form.With(std::wstring(texts.Get("Editor.applyRow"))).enabled,
              "Applied, the panel rests.");

        // Hits: Auto is twelve to a whole note (the roll is a quarter of one long now: 3).
        auto &hits = *form.Fields()[4];
        const auto automatic = AutoHitCount(state.Document().Timeline(), {1, {1, 4}}, {1, {1, 2}});
        Check(automatic == 3 && hits.typed.empty() && hits.placeholder == std::to_wstring(*automatic),
              "An empty hit count shows the automatic one, pale.");
        form.Press(form.With(L"+"));
        Check(form.Fields()[4]->typed == "4" && !form.With(std::wstring(text.autoHits)).lit, "+ starts from Auto.");
        for (int press = 0; press < 6; ++press)
            form.Press(form.With(std::wstring(display_text::Minus)));
        Check(form.Fields()[4]->typed == "1", "− stops at one hit.");
        Check(form.Fields()[4]->step("1024", 1) == "1024" && form.Fields()[4]->step("x", -1) == "2",
              "↑ stops at 1024; a count that is not one steps from Auto.");
        form.Press(form.With(std::wstring(text.autoHits)));
        Check(form.Fields()[4]->typed.empty() && form.With(std::wstring(text.autoHits)).lit, "Auto empties the count.");
        // Revert puts the note's own values back.
        form.Type(*form.Fields()[0], "7");
        form.Commit(*form.Fields()[0]);
        form.Press(form.With(std::wstring(texts.Get("Editor.revert"))));
        Check(form.Fields()[0]->typed == "2" && !form.With(std::wstring(texts.Get("Editor.applyRow"))).enabled,
              "Revert drops the draft.");

        // A refused Apply keeps what was typed: a long note cannot end before it starts.
        form.Type(*form.Fields()[2], "1");
        form.Commit(*form.Fields()[2]);
        const auto revision = state.Document().Revision();
        form.Press(form.With(std::wstring(texts.Get("Editor.applyRow"))));
        Check(state.Document().Revision() == revision && !state.Status().Empty(), "A refused Apply says why.");
        show();
        Check(form.Fields()[2]->typed == "1", "A refused Apply keeps the draft.");
        // Another kind of the same group: Tick Roll has a tick, not hits, so the rows are declared again.
        const auto changeKind = [&](const std::size_t index) {
            const auto kinds = std::ranges::find_if(form.items, [](const auto &item) { return item.options != 0; });
            Check(kinds != form.items.end(), "A long note shows its group's kinds.");
            state.FinishBuild();
            const auto choose = kinds->choose;
            choose(index);
            return state.NeedsRebuild();
        };
        const auto kindOf = [](const int tool) {
            const auto group = Find(tool)->group;
            std::size_t index = 0;
            for (const Tool &each : Tools)
            {
                if (each.id == tool)
                    break;
                index += each.group == group ? 1U : 0U;
            }
            return index;
        };
        const int tickRoll = static_cast<int>(TaikoNoteType::TickRoll), roller = static_cast<int>(TaikoNoteType::Roll);
        form.Press(form.With(std::wstring(texts.Get("Editor.revert"))));
        Check(changeKind(kindOf(tickRoll)), "A kind with other rows asks for the panel again.");
        show();
        Check(form.Shows(text.tickDivision) && !form.Shows(text.hitCount), "A Tick Roll shows its tick, not hits.");
        form.Type(*form.Fields()[4], "8");
        form.Commit(*form.Fields()[4]);
        form.Press(form.With(std::wstring(texts.Get("Editor.applyRow"))));
        const auto ticked = state.Document().FindNote(ids(2));
        Check(ticked->head.note.keyType == tickRoll &&
                  std::ranges::find(ticked->head.note.extraData, "TickDivision=8") != ticked->head.note.extraData.end(),
              "Apply writes the tick typed for the Tick Roll.");
        show();
        Check(changeKind(kindOf(roller)), "Back to a Roll the rows change again.");
        show();
        Check(form.Shows(text.hitCount) && !form.Shows(text.tickDivision), "A Roll shows its hits.");
        form.Press(form.With(std::wstring(texts.Get("Editor.applyRow"))));
        show();
        Check(!changeKind(kindOf(static_cast<int>(TaikoNoteType::BigRoll))), "A Big Roll has a Roll's rows.");
        form.Press(form.With(std::wstring(texts.Get("Editor.revert"))));
        // Another note drops the draft and shows its own values.
        const std::array don{ids(0)};
        state.SelectNotes(don);
        show();
        Check(form.Shows(text.toolVariants[0]) && form.Fields()[0]->typed == "1" && form.Fields().size() == 3,
              "Another note shows its own values.");
        state.SelectNotes(roll);
        show();
        Check(form.Fields()[0]->typed == "2", "The roll's draft went with it.");

        // Several notes: how many and of which kinds.
        const std::array both{ids(0), ids(1)};
        state.SelectNotes(both);
        show();
        Check(form.Shows(L"2") && counts() == Counts{L"1", L"1", L"0", L"0"} &&
                  !form.Shows(texts.Get("MusicSelect.durationLabel")),
              "Several notes show their counts, without the chart's length.");

        // Placing selects nothing: the selection stays as it was (selecting is the Select tool's).
        state.SelectTool(1);
        Accept(state.PlaceNote({3, {}}));
        state.SelectTool(11);
        Accept(state.PlaceNote({4, {}}));
        Accept(state.PlaceNote({4, {1, 2}}));
        Check(state.SelectedNoteIds() == std::set<std::size_t>{ids(0), ids(1)}, "Placing selects nothing.");

        // Stress: 500 selections over two kinds declare the rows only when the kind changes.
        PatternDocument many;
        many.baseBpm = 120;
        for (std::int64_t i = 0; i < 500; ++i)
            many.notes.push_back({{i / 4, {i % 4, 4}}, i % 2 == 0 ? 1 : 2, 0});
        EditorWorkspace busy(skin, CreateEditorMode("Taiko"), MakeEditorPtr(many));
        RecordingForm stressed;
        const auto began = std::chrono::steady_clock::now();
        for (const auto &note : busy.Document().Pattern().notes)
        {
            const std::array one{note.sourceOrder};
            busy.SelectNotes(one);
            busy.Mode().ShowNotePanel(stressed, busy, texts);
        }
        const auto elapsed =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
        Check(stressed.resets == 1 && stressed.items.size() < 40, "Notes of one group keep the rows.");
        std::cout << "Note Inspector: counts, typing, Enter, Apply, Revert, hits, refusal, selection passed; 500 "
                     "selections "
                  << elapsed << " ms." << std::endl;
    }

    // The marks the list, the strip and the timeline share (EditorChangeMarks): every change once, in its row, with
    // its kind's colour; Highlight's spans from each On to the next Off, the last one open to the end.
    void TestChangeMarks(const BuiltInAssets &assets)
    {
        PatternDocument pattern;
        pattern.baseBpm = 120;
        pattern.timing = {{{2, {}}, TimingDirectiveType::Bpm, 180}};
        EffectDocument effects;
        effects.hitSounds["1"] = "pop.wav";
        const auto zone = [](const std::int64_t measure, const bool on) {
            EffectCommand command;
            command.position = {measure, {}};
            command.kind = MakeEffectKind(EffectCommandType::Highlight);
            command.beginValue = command.endValue = on ? 1 : 0;
            command.curve = AutomationCurve::Step;
            return command;
        };
        effects.commands = {zone(1, true), zone(3, false), zone(5, true)};
        effects.hitSoundChanges = {{{4, {}}, "1", 2}};
        const auto document = MakeEditor(pattern, effects);
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const auto &looks = themeOwner->Compose();
        const std::array<EditorSoundChoice, 2> choices{EditorSoundChoice{1, L"Don", L"Don"},
                                                       EditorSoundChoice{2, L"Kat", L"Kat"}};
        const auto marks = ChangeMarks(document, looks, choices);
        const auto same = [](const Color a, const Color b) {
            return std::array{a.red, a.green, a.blue, a.alpha} == std::array{b.red, b.green, b.blue, b.alpha};
        };
        Check(marks.size() == 5 && marks[0].row == EditorPanel::Timing && same(marks[0].color, looks.kinds.bpm),
              "The timing directive is the first mark, in the BPM colour.");
        Check(marks[1].row == EditorPanel::Zones && same(marks[1].color, looks.zoneColors[1]),
              "Zones take their zone colour.");
        Check(marks[4].row == EditorPanel::HitSounds && marks[4].index == 3 && same(marks[4].color, looks.kinds.kat),
              "A hit sound change follows the commands with its key's colour.");
        const auto end = document.Timeline().Compile({8, {}});
        const auto spans = HighlightSpans(BuildAutomationTrack(document, EffectCommandType::Highlight, {}, true), end);
        const auto at = [&document](const std::int64_t measure) { return document.Timeline().Compile({measure, {}}); };
        Check(spans.size() == 2 && spans[0] == std::pair{at(1), at(3)} && spans[1].second == end,
              "Highlight is on from each On to the next Off, the last one to the end.");
        std::cout << "Change marks: rows, colours and Highlight spans passed." << std::endl;
    }

    // The workspace lends each automation track built once for an edit (ComposeAutomationTracks): asked for again it is
    // the same track, another lane leaves it in place, and an edit and its Undo build it again from the changed effects.
    void TestAutomationTrackCache(const BuiltInAssets &assets)
    {
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 120;
        const auto parsed = ChartParser{}.ParseEffect("Version: 1\n[Sounds]\n1, 0/1, #Volume HitSound, Value=0.5\n"
                                                      "2, 0/1, #Volume TickSound, Value=0.25\n"
                                                      "3, 0/1, Area, 5, 0/1, #Volume HitSound, From=0.5, To=1, "
                                                      "Curve=Linear\n",
                                                      "tracks.yme");
        Check(parsed.Succeeded(), "The track fixture parses.");
        SkinSetSelection skin{assets};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(pattern, parsed.document));
        state.Initialize();
        const auto asBuilt = [&state](const ComposeAutomationTrack &lent, const std::string_view target) {
            const auto built = BuildAutomationTrack(state.Document(), EffectCommandType::BusVolume, target, false);
            return lent.commands == built.commands && lent.spans == built.spans;
        };
        const auto *hit = &state.AutomationTrack(EffectCommandType::BusVolume, "HitSound", false);
        Check(hit->commands.size() == 2 && asBuilt(*hit, "HitSound"), "The lent track is the document's.");
        Check(&state.AutomationTrack(EffectCommandType::BusVolume, "HitSound", false) == hit,
              "Asked for again before an edit, the same track is lent.");
        const auto &tick = state.AutomationTrack(EffectCommandType::BusVolume, "TickSound", false);
        Check(tick.commands.size() == 1 && &state.AutomationTrack(EffectCommandType::BusVolume, "HitSound", false) == hit &&
                  asBuilt(*hit, "HitSound"),
              "Another lane leaves the first track in place.");
        Check(&state.AutomationTrack(EffectCommandType::BusVolume, "TickSound", true) ==
                  &state.AutomationTrack(EffectCommandType::BusVolume, {}, true),
              "A track of every target is one track whatever target is named.");

        auto fewer = state.Document().Effects();
        fewer.commands.pop_back();
        Accept(state.Replace(state.Document().Pattern(), fewer));
        hit = &state.AutomationTrack(EffectCommandType::BusVolume, "HitSound", false);
        Check(hit->commands.size() == 1 && asBuilt(*hit, "HitSound"), "After an edit the track is built again.");
        state.Undo();
        hit = &state.AutomationTrack(EffectCommandType::BusVolume, "HitSound", false);
        Check(hit->commands.size() == 2 && asBuilt(*hit, "HitSound") &&
                  asBuilt(state.AutomationTrack(EffectCommandType::BusVolume, "TickSound", false), "TickSound"),
              "After Undo every track is built again from the effects it brought back.");
        std::cout << "Automation tracks: lent once per edit, built again after an edit and its Undo passed." << std::endl;
    }

    // The hit sound row's graph draws the changes in its time span from the entries compiled once per edit; a seek shows
    // the span there, and an edit that moves a change moves its chip.
    void TestHitSoundGraph(const EngineServices &services, TextCatalog &texts, const BuiltInAssets &assets)
    {
        SkinSetSelection skin{assets};
        const UiFonts fonts{assets};
        const auto theme = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 120;
        pattern.notes = {{{0, {}}, 1, 0}, {{80, {}}, 1, 0}};
        EffectDocument effects;
        effects.hitSounds = {{"a", "a.wav"}, {"b", "b.wav"}, {"c", "c.wav"}};
        effects.hitSoundChanges = {{{0, {1, 4}}, "a", 1}, {{0, {1, 2}}, "b", 2}, {{60, {}}, "c", 1}};
        auto owned = std::make_unique<EditorWorkspace>(skin, CreateEditorMode("Taiko"), MakeEditorPtr(pattern, effects));
        owned->Initialize();
        EditorTestScreen screen(services, texts, std::move(owned), skin, *theme);
        auto &state = screen.State();
        state.SelectTab(EditorTab::Compose);
        state.OpenPanel(EditorPanel::HitSounds);
        screen.Frame();
        const auto choices = state.Mode().SoundChoices(texts);
        Check(choices.size() >= 2, "Taiko has Don and Kat sounds.");
        const auto chip = [&choices](const std::size_t key, const std::wstring_view index) {
            return choices[key].label + L" " + std::wstring(index);
        };
        Check(screen.DrawsText(chip(0, L"a")) && screen.DrawsText(chip(1, L"b")) && !screen.DrawsText(chip(0, L"c")),
              "The graph draws the changes near the cursor and not the one a minute later.");
        const auto measure = [&state](const std::int64_t at) {
            return static_cast<double>(state.Document().Timeline().Compile({at, {}}).count()) / 1000;
        };
        Accept(state.Seek(measure(60)));
        screen.Frame();
        Check(screen.DrawsText(chip(0, L"c")) && !screen.DrawsText(chip(0, L"a")),
              "After a seek the graph draws the changes of the span there.");
        Accept(state.Seek(0));
        auto moved = state.Document().Effects();
        moved.hitSoundChanges.back().position = {0, {3, 4}};
        Accept(state.Replace(state.Document().Pattern(), moved));
        screen.Frame();
        Check(screen.DrawsText(chip(0, L"c")) && screen.DrawsText(chip(0, L"a")),
              "A change moved near the cursor is drawn there after the edit.");
        std::cout << "Hit sound graph: changes in the span, after a seek and after an edit passed." << std::endl;
    }

    // A long body selected in either view resolves its head and keeps the audio cursor.
    void TestLongBodySelection(const BuiltInAssets &assets, const TestCatalogs &catalogs)
    {
        PatternDocument pattern;
        pattern.notes = {{{0, {}}, 11, 1, {}, {"HitCount=6"}}, {{40, {}}, 11, 2}};
        SkinSetSelection skin{assets};
        EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(pattern));
        state.ShowView(ComposeView::Score);
        state.SelectTool(0);
        RecordingCanvas score;
        state.Mode().DrawChart(score, state, catalogs.Get(Language::English));
        Accept(state.Mode().EditScore(state, {800, ScoreY}, false));
        RecordingForm panel;
        state.Mode().ShowNotePanel(panel, state, catalogs.Get(Language::English));
        Check(panel.Shows(L"6") && state.TimeMilliseconds() == 0,
              "A long body spanning the viewport must select its source without moving the cursor.");
        state.ShowView(ComposeView::Realtime);
        Accept(state.Seek(8000));
        state.Mode().DrawChart(score, state, catalogs.Get(Language::English));
        Accept(state.Mode().EditScore(state, {800, LaneY}, false));
        state.SelectNotes({});
        state.Mode().ShowNotePanel(panel, state, catalogs.Get(Language::English));
        Accept(state.Mode().EditScore(state, {800, LaneY}, false));
        state.Mode().ShowNotePanel(panel, state, catalogs.Get(Language::English));
        Check(panel.Shows(L"6") && state.TimeMilliseconds() == 8000,
              "Realtime body selection must preserve the audio cursor and resolve the head.");
    }
} // namespace

namespace
{
    // An alert (or a click elsewhere, or a save) ends typing: the composition goes into the field's text before
    // the field commits, so the document gets every character the user saw.
    void TestEditorEndEditing(ScreenVisual2DManager &visuals, const EngineServices &services, TextCatalog &texts)
    {
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 120;
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const UiTheme &theme = *themeOwner;
        EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(pattern, EffectDocument{}));
        state.Initialize();
        ChartLoadWorkers previewWorkers; // Before the view, which borrows them.
        const auto viewOwner = std::make_unique<EditorView>(visuals, state, texts, skin, theme, previewWorkers);
        EditorView &view = *viewOwner;
        view.Initialize(services);
        const EditorActionContext context{view, state, texts};
        QuietTextHost host;
        Visual2DCanvas canvas;
        auto &parent = canvas.Root().CreateChild("Fields");
        EditorTextFields fields{theme};
        fields.Initialize(parent, &host);
        std::string committed;
        fields.Begin();
        fields.Declare(
            "Name", {0, 0, 200, 30}, L"",
            [&committed](const EditorActionContext &, const std::string &typed) -> std::optional<EditorMessage>
            {
                committed = typed;
                return std::nullopt;
            },
            false);
        fields.End();
        Visual2DKeyboardRouter keyboard;
        Check(keyboard.Focus(canvas, parent.Children()[0]->Id(), &host), "The editor field takes the focus.");
        const std::vector<TextInputEvent> events{{TextInputEvent::Character{U'a'}},
                                                 {TextInputEvent::CompositionUpdate{L"한", 1, 0, 0}}};
        const KeyboardCanvas entry{&canvas, nullptr, {}};
        static_cast<void>(keyboard.Process({&entry, 1}, {events, &host}));
        Check(!fields.Update(context), "Typing commits nothing yet.");
        Check(!fields.EndEditing(context, keyboard) && committed == utf8::ToUtf8Lossy(L"a한") && !keyboard.HasFocus(),
              "Ending typing commits the composition with the typed text and gives the keyboard up.");
        fields.Shutdown();
        view.Shutdown();
    }
} // namespace

void TestEditorModes(ScreenVisual2DManager &visuals, const EngineServices &services,
                     TextCatalog &texts,
                     const std::function<const std::vector<DrawPacket> &()> &packets)
{
    // One set for the whole run of mode tests; each test below lends it to its own skin selection.
    const BuiltInAssets assets = InstallTestAssets();
    const TestCatalogs catalogs{assets};
    TestPlayableNotesFollowEdits();
    TestNotesAtLongNoteEnds();
    TestCheckedPositions();
    TestChartBackgroundBounds();
    TestImageBoxes();
    TestChartBackgroundPreviews(texts);
    TestPreviewPlay(assets);
    TestPreviewView(services, texts, assets);
    TestRealtimeEditArea(assets, catalogs);
    TimePreviewRebuild(texts, assets);
    TimeComposeRedraws(services, texts, assets);
    TestHitSoundGraph(services, texts, assets);
    TestPlayableNotesMatchRangePairing();
    TestInitialSelectionAndRealtimeGrid();
    TestLaneArrangement(catalogs);
    TestVorbisAudioView(visuals, services, texts, packets);
    TestToolKeyOrder();
    TestTaikoToolGroups(texts);
    TestInspectorAcrossViews(assets, catalogs);
    TestLongBodySelection(assets, catalogs);
    TestNotePanel(assets, catalogs);
    TestChangeMarks(assets);
    TestAutomationTrackCache(assets);
    TestBalloonColors(assets, catalogs);
    TestToolIcons(assets, catalogs);
    TestTaikoEditing();
    TestTaikoPlacementConflicts();
    TestLongPlacementPreview();
    TestFindReplacePatterns();
    TestTaikoScoreInteractions();
    TestPreviewMatchesPlay();
    TestRealtimeZoomAndTransport();
    TestBeatGridFollowsMeasures();
    TestLastNoteSeeking();
    TestSelectionClipboardAndHistory();
    TestDelayViewsAndSnapping();
    TestRealtimeLongNoteEnds();
    TestRealtimeTailWithoutHeadInView();
    TestRealtimeEndWithoutStart();
    TestTimingRowApply();
    TestTempoKeepsCursorInMeasures();
    TestScoreSystemBreaks();
    TestScoreViewRules();
    TestScoreScrollAndZoom(assets, catalogs);
    TimeScoreDraw(assets, catalogs);
    TestScoreSkinNotes(assets, catalogs);
    TestComposePanelEdits();
    TestSeekAndEffectEdits();
    TestInspectorMusicalTiming();
    TestRealtimeIgnoresScrollEffects();
    TestEditorDocumentLoader();
    TestEditorSaveRecordVersions();
    TestNewDifficultyDraft();
    TestCurveFailureStatus(visuals, services, texts);
    TestEditorEndEditing(visuals, services, texts);
    auto mode = std::make_unique<ProbeMode>();
    auto *probe = mode.get();
    SkinSetSelection skin{assets};
    const UiFonts fonts{assets};
    const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
    const UiTheme &theme = *themeOwner;
    EditorWorkspace state(skin, GameplayLaunchRequest{}, std::move(mode));
    state.Initialize();
    state.UpdateAnalysis();
    Check(!state.Analysis().Running(), "A mode without audio sources must not start the worker.");
    RecordingCanvas palette;
    state.Mode().DrawTools(palette, state, texts);
    palette.actions.front()();
    Accept(state.Mode().EditScore(state, {625, 280}, false));
    Check(state.Document().Notes().front().note.keyType == 70 &&
              state.Document().Notes().front().note.position.measure == 2,
          "Alternative mode tools/vertical coordinates did not reach the document adapter.");
    AcceptSave(state.Save());
    Check(static_cast<const ProbeDocument &>(state.Document()).saved, "Save bypassed the selected format adapter.");
    static_cast<void>(state.Analysis().CacheAudioMarkers(state.Document(), state.DocumentKey(), state.Mode()));
    static_cast<void>(state.Analysis().CacheAudioMarkers(state.Document(), state.DocumentKey(), state.Mode()));
    Check(probe->markerCalls == 1 && state.Analysis().Markers().front().sound == "ProbeCue",
          "Common analysis must use the mode marker policy and cache the document revision.");
    Accept(state.PlaceNote({3, {}}));
    static_cast<void>(state.Analysis().CacheAudioMarkers(state.Document(), state.DocumentKey(), state.Mode()));
    Check(probe->markerCalls == 2, "An edit must invalidate the mode marker cache.");
    ChartLoadWorkers previewWorkers; // Before the view, which borrows them.
    const auto viewOwner = std::make_unique<EditorView>(visuals, state, texts, skin, theme, previewWorkers); // On the heap: tests keep their stack small.
    EditorView &view = *viewOwner;
    view.Initialize(services);
    const auto hasText = [&](std::wstring_view text)
    { return std::ranges::any_of(packets(), [text](const auto &p) { return PacketText(p) && PacketText(p)->value == text; }); };
    visuals.Render({});
    Check(hasText(L"PROBE TOOL") && hasText(L"PROBE CHART") && !hasText(L"DON"),
          "Common view rendered Taiko instead of the selected mode.");
    state.SelectTab(EditorTab::Metadata);
    view.Build();
    visuals.Render({});
    Check(hasText(L"PROBE FORMAT METADATA") && !hasText(L"Chart by"),
          "Metadata view is still tied to YMP/YMM.");
    // The Metadata form shows values again only when the document, the drafts or the layout moved.
    const int shows = probe->metadataShows;
    Check(shows > 0, "Opening Metadata shows the mode's form.");
    static_cast<void>(state.Seek(state.TimeMilliseconds() + 1));
    view.Build();
    Check(probe->metadataShows == shows, "Moving the time leaves the Metadata form alone.");
    state.EditTimingForm([](auto &draft) { draft.measure = "2"; });
    view.Build();
    Check(probe->metadataShows == shows, "A Compose draft leaves the Metadata form alone.");
    state.SelectTab(EditorTab::Metadata);
    view.Build();
    Check(probe->metadataShows == shows + 1, "A layout change shows the Metadata form again.");
    // The Inspector shows a hit sound change of the probe's own sound choice once one is selected.
    EffectDocument sounds = state.Document().Effects();
    sounds.hitSounds["1"] = "probe.wav";
    sounds.hitSoundChanges.push_back({{0, {}}, "1", 1});
    Accept(state.Replace(state.Document().Pattern(), std::move(sounds)));
    state.OpenPanel(EditorPanel::HitSounds);
    Accept(state.SelectListRow(state.Document().Effects().commands.size(), false, false));
    view.Build();
    visuals.Render({});
    Check(hasText(L"PROBE SOUND"), "Effects view still assumes exactly Don/Kat sound choices.");
    state.ClosePanel();
    state.SelectTab(EditorTab::Compose);
    probe->failDrawing = true;
    const auto oldCalls = probe->chartCalls;
    InputState input;
    const UpdateContext update{0, 0, 1, input, *services.audio, {}};
    Check(!view.Update(update), "Drawing error must not leave the editor.");
    visuals.Render({});
    Check(state.Status() == EditorMessage::Literal("Injected chart drawing failure.") &&
              hasText(L"Injected chart drawing failure.") && !state.NeedsRebuild(),
          "Drawing failure must render its status and stop automatic retry.");
    Check(probe->chartCalls == oldCalls + 1, "Drawing failure must render its status and stop automatic retry.");
    static_cast<void>(view.Update(update));
    Check(probe->chartCalls == oldCalls + 1, "A failed build retried without a new action.");
    probe->failDrawing = false;
    state.SelectTab(EditorTab::Metadata);
    static_cast<void>(view.Update(update));
    visuals.Render({});
    Check(hasText(L"PROBE FORMAT METADATA"), "Navigation must recover from a drawing failure.");
    // A position the chart draw cannot compute ends the build the same way, with its keyed reason in the language.
    probe->failPosition = true;
    state.SelectTab(EditorTab::Compose);
    const auto positionCalls = probe->chartCalls;
    Check(!view.Update(update), "A failed position must not leave the editor.");
    visuals.Render({});
    Check(state.Status() == EditorMessage::Keyed("Editor.errors.fractionTooFine") && !state.NeedsRebuild(),
          "A failed position must end the build with its reason and stop automatic retry.");
    Check(hasText(L"This N/D is too fine to compute exactly with the chart's other fractions."),
          "The failure screen must show the reason's text.");
    static_cast<void>(view.Update(update));
    Check(probe->chartCalls == positionCalls + 1, "A failed position must not be drawn again without a new action.");
    probe->failPosition = false;
    state.SelectTab(EditorTab::Metadata);
    static_cast<void>(view.Update(update));
    visuals.Render({});
    Check(hasText(L"PROBE FORMAT METADATA"), "Navigation must recover from a failed position.");
    view.Shutdown();
    Check(visuals.CanvasCount() == 0, "Mode replacement retained the previous editor Canvas.");
}
