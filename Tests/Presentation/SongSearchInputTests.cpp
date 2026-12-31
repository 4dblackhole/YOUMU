#include "MusicSelectTestInput.h"
#include "SongSearchInputTests.h"
#include "App/AssetPaths.h"
#include "App/GameDataPaths.h"
#include "TestAssets.h"
#include "GameScene/MusicSelectScene/Submodules/MusicSelectView.h"
#include "Presentation/UiKit.h"
#include "../SongSelectionEdits.h"
#include "../CommandChecks.h"
#include <Windows.h>
#include <algorithm>
#include <chrono>
#include <vector>
#include <iostream>
#include <optional>
#include <stdexcept>

using namespace PhantomCore;

namespace
{
    void Check(bool value, const char *message)
    {
        if (!value)
        {
            std::cerr << message << '\n';
            throw std::runtime_error(message);
        }
    }
    struct Report { bool tested{}, rendered{}, measured{}, cleaned{}; };
    // Shown: the node and every ancestor are visible.
    bool Shown(const Visual2DNode &node)
    {
        for (const Visual2DNode *at = &node; at; at = at->Parent())
            if (!at->IsVisible()) return false;
        return true;
    }
    // The N of a field box named "...Field.N" (the parent of the field's text field).
    int FieldNumber(const Visual2DNode &input)
    {
        const std::string &name = input.Parent()->Name();
        return std::stoi(name.substr(name.rfind('.') + 1));
    }
    Visual2DNode *Find(Visual2DNode &node, std::string_view name)
    {
        if (node.Name() == name) return &node;
        for (const auto &child : node.Children())
            if (auto *found = Find(*child, name)) return found;
        return nullptr;
    }
    class SearchClient final : public IGameClient
    {
      public:
        explicit SearchClient(Report &report) : report_(report) {}
        EngineConfig GetEngineConfig() const override
        {
            EngineConfig config;
            config.windowTitle = L"YOUMU.NativeSearch.Test";
            config.showWindow = false;
            config.audio.preferredBackend = AudioOutputBackend::NoSound;
            return config;
        }
        void Initialize(const EngineServices &services) override
        try
        {
            visuals_.Initialize(*services.visual2DRendering, {1280, 720});
            SongCatalogEntry song, other;
            song.music.names = {"Angel Dream", "天使の夢", "천사의 꿈"};
            song.patterns.resize(1);
            song.patterns[0].noteCount = 100;
            song.patterns[0].pattern.baseBpm = 150;
            song.patterns[0].pattern.mode = "Taiko";
            song.patterns[0].patternPath = L"Songs/Angel Dream/Chart/Set/dream.ymp";
            song.patterns[0].backgroundPath = assets_.ResolveDefaultSkin(L"Result/Background/Sky.png");
            other.music.names = {"Other song"};
            other.patterns.resize(1);
            other.patterns[0].noteCount = 200;
            other.patterns[0].pattern.baseBpm = 90;
            other.patterns[0].pattern.mode = "Taiko";
            EditCatalog(state_, [&](auto &catalog) { catalog.songs = {song, other}; });
            view_ = std::make_unique<MusicSelectView>(visuals_, state_, CreateSongSelectRole(SongSelectPurpose::Gameplay)->Features(), texts_, options_, skin_,
                                                      theme_, PlayRecordDatabasePath(assets_.ExecutableDirectory()));
            view_->Initialize(services);
            const HWND parent = FindWindowW(nullptr, L"YOUMU.NativeSearch.Test");
            DWORD process{};
            GetWindowThreadProcessId(parent, &process);
            Check(process == GetCurrentProcessId(), "Search test owns its window.");
            auto *canvas = visuals_.FindCanvas(1);
            auto *searchNode = canvas ? Find(canvas->Root(), "SearchInput") : nullptr;
            if (!searchNode) throw std::runtime_error("Search uses an engine text field.");
            search_ = searchNode->GetComponent<TextFieldComponent>();
            if (!search_) throw std::runtime_error("The search node has a text field component.");
            Check(edits(parent).empty(), "Search draws no native editor.");
            Check(search_->HasKeyboardFocus() && search_->IsSearchBox(),
                  "Song select opens with the search box focused.");
            InputState input;
            const auto query = [&](const std::wstring_view value)
            {
                Type(value);
                Check(state_.SearchText() == value && state_.VisibleSongs() == std::vector<std::size_t>{0},
                      "Typed Unicode text updates real song results in the same Update.");
            };
            query(L"angel");
            query(L"dream angel");
            query(L"天使");
            query(L"천사");
            query(L"angel");
            input = {};
            InputStateTestAccess::Text(input, {TextInputEvent::Character{U' '}});
            InputStateTestAccess::Key(input, VK_SPACE, true);
            Check(!view_->Update(input, 0) && state_.SearchText() == L"angel ",
                  "A typed space edits the query without starting gameplay.");
            for (const auto key : {VK_RETURN, VK_ESCAPE})
            {
                // The IME takes Enter and Escape while composing: the field sees no edit key, the Raw stream does.
                input = {};
                InputStateTestAccess::Text(input, {TextInputEvent::CompositionUpdate{L"ㅎ", 1, 0, 0}});
                InputStateTestAccess::Key(input, static_cast<std::uint16_t>(key), true);
                Check(!view_->Update(input, 0) && search_->HasKeyboardFocus(),
                      "IME Enter/Escape must stay inside the search field.");
                input = {};
                InputStateTestAccess::Text(input, {TextInputEvent::CompositionUpdate{}});
                InputStateTestAccess::Text(input, {TextInputEvent::CompositionEnd{}});
                static_cast<void>(view_->Update(input, 0));
            }
            Check(!Press(VK_SPACE) && state_.SearchText() == L"angel ", "Space never starts, with a search in the box.");
            Check(Asks<SongSelectCommand::Launch>(Press(VK_RETURN)) && search_->HasKeyboardFocus() &&
                      state_.SearchText() == L"angel ",
                  "Enter starts the searched song and the box keeps the keyboard.");
            TestKeyboard();
            Check(!services.windowControl->SetClientSize({960, 540}), "Resize the search window.");
            visuals_.OnResize(960, 540);
            view_->OnResize(960, 540);
            const auto bounds = searchNode->BoundsInCanvas();
            const auto logical = canvas->LogicalSize();
            Check(bounds.x >= -logical.width / 2 && bounds.x + bounds.width <= logical.width / 2,
                  "The search field stays inside the Canvas after a resize.");
            input = {};
            InputStateTestAccess::Key(input, VK_LCONTROL, true);
            InputStateTestAccess::Key(input, 'O', true);
            static_cast<void>(view_->Update(input, .3));
            Check(!search_->HasKeyboardFocus(), "Options cover the search and take its keyboard.");
            const std::wstring untouched = state_.SearchText();
            Send({{TextInputEvent::Character{U'z'}}});
            Check(state_.SearchText() == untouched, "What is typed over the options does not reach the search.");
            view_->SetVisible(false);
            Check(!search_->HasKeyboardFocus(), "Hidden scene releases search focus.");
            view_->SetVisible(true);
            Check(!search_->HasKeyboardFocus(), "The options drawer still covers a returning screen.");
            input = {};
            InputStateTestAccess::Key(input, VK_LCONTROL, true);
            InputStateTestAccess::Key(input, 'O', true);
            static_cast<void>(view_->Update(input, .3));
            input = {};
            static_cast<void>(view_->Update(input, .3));
            Check(search_->HasKeyboardFocus(), "The search box takes the keyboard back as the options close.");
            TestFilters();
            StressSearch();
            report_.tested = true;
        }
        catch (const std::exception &error)
        {
            std::cerr << "Native search initialization: " << error.what() << '\n';
            throw;
        }
        // What the window records while the box has the keyboard, in one Update.
        std::optional<SongSelectCommand::Any> Send(const std::vector<TextInputEvent> &events)
        {
            InputState input;
            for (const auto &event : events)
                InputStateTestAccess::Text(input, TextInputEvent{event});
            return view_->Update(input, 0);
        }
        // A key as the window delivers it: the Raw key and, while a field has the keyboard, its edit key.
        std::optional<SongSelectCommand::Any> Press(const std::uint16_t key,
                                                    std::vector<TextInputEvent> events = {})
        {
            InputState input;
            InputStateTestAccess::Key(input, key, true);
            events.push_back({TextInputEvent::EditKey{key, false, false, false}});
            for (auto &event : events)
                InputStateTestAccess::Text(input, std::move(event));
            return view_->Update(input, 0);
        }
        // A key the IME takes: the Raw stream sees it, the window records no edit key for it.
        std::optional<SongSelectCommand::Any> PressInIme(const std::uint16_t key)
        {
            InputState input;
            InputStateTestAccess::Key(input, key, true);
            return view_->Update(input, 0);
        }
        // Runs of letters, song keys, Enter and Escape on the two songs (the box holds the keyboard throughout).
        void TestKeyboard()
        {
            const auto typeText = [&](const std::wstring_view value) {
                std::vector<TextInputEvent> events;
                for (const wchar_t unit : value)
                    events.push_back({TextInputEvent::Character{static_cast<char32_t>(unit)}});
                Check(!Send(events), "Typing must not issue scene commands.");
            };
            const auto listed = [&] { return state_.VisibleSongs().size(); };
            const auto atEnd = [&] {
                return search_->Caret() == search_->Text().size() &&
                       search_->SelectionStart() == search_->SelectionEnd();
            };
            Check(!Press(VK_ESCAPE) && state_.SearchText().empty() && listed() == 2,
                  "Escape with a search empties it and stays.");
            Check(Asks<SongSelectCommand::Back>(Press(VK_ESCAPE)), "The next Escape goes back.");

            // Letters, arrows, letters, Enter; no click and no Ctrl+F.
            typeText(L"e");
            Check(listed() == 2 && state_.FocusedPosition() == 0, "Typing searches at once.");
            Check(!Press(VK_RIGHT) && state_.FocusedPosition() == 1 && atEnd(), "Right moves to the next song.");
            Check(!Press(VK_LEFT) && state_.FocusedPosition() == 0 && atEnd(), "Left moves back; the caret stays.");
            Check(!Press(VK_HOME) && atEnd(), "Home does not move the caret.");
            Check(!Press(VK_DOWN) && state_.FocusedPosition() == 1, "Down moves on to the next song's difficulty.");
            Check(!Press(VK_UP) && state_.FocusedPosition() == 0, "Up returns.");
            typeText(L"a");
            Check(state_.SearchText() == L"ea" && listed() == 1, "Letters after arrows go on the search.");
            Check(Asks<SongSelectCommand::Launch>(Press(VK_RETURN)), "Enter starts the searched chart.");

            // Space types; it never starts, with or without a search.
            Press(VK_ESCAPE);
            InputState space;
            InputStateTestAccess::Key(space, VK_SPACE, true);
            InputStateTestAccess::Text(space, {TextInputEvent::Character{U' '}});
            Check(!view_->Update(space, 0) && state_.SearchText() == L" " && listed() == 2,
                  "Space in an empty box types a space and starts nothing.");
            Check(!Press(VK_ESCAPE) && state_.SearchText().empty(), "Escape empties a search of one space.");

            // Keys during a composition are the IME's.
            typeText(L"e");
            Send({{TextInputEvent::CompositionUpdate{L"ㅎ", 1, 0, 0}}});
            for (const auto key : {VK_RETURN, VK_ESCAPE, VK_RIGHT, VK_DOWN})
                Check(!PressInIme(static_cast<std::uint16_t>(key)) && state_.SearchText() == L"e" &&
                          state_.FocusedPosition() == 0,
                      "Enter, Escape and arrows during a composition belong to the IME.");
            Send({{TextInputEvent::CompositionUpdate{}}, {TextInputEvent::CompositionEnd{}}});
            // A Korean IME ends the composition with the key that it then hands on: that press is still its own.
            Send({{TextInputEvent::CompositionUpdate{L"n", 1, 0, 0}}});
            Check(!Press(VK_RETURN, {{TextInputEvent::CompositionCommit{L"n"}}, {TextInputEvent::CompositionEnd{}}}) &&
                      state_.SearchText() == L"en",
                  "The Enter that ends a composition only ends it.");
            Press(VK_ESCAPE);
            Check(state_.SearchText().empty() && listed() == 2, "Escape after the composition empties the search.");

            // An empty result takes the arrows and Enter without moving or starting, and Escape brings the list back.
            typeText(L"zzz");
            Check(listed() == 0, "Nothing matches.");
            for (const auto key : {VK_LEFT, VK_RIGHT, VK_UP, VK_DOWN, VK_RETURN})
                Check(!Press(static_cast<std::uint16_t>(key)), "An empty list has nothing to move to or start.");
            Check(!Press(VK_ESCAPE) && listed() == 2, "Escape on an empty result empties the search.");

            // Ctrl+F selects the search so that typing replaces it.
            typeText(L"angel");
            InputState find;
            InputStateTestAccess::Key(find, VK_LCONTROL, true);
            InputStateTestAccess::Key(find, 'F', true);
            static_cast<void>(view_->Update(find, 0));
            typeText(L"other");
            Check(state_.SearchText() == L"other", "Ctrl+F selects the whole search.");
            Press(VK_ESCAPE);

            // Short stress: quick turns of typing, song keys and Escape end where they began.
            constexpr int Rounds = 300;
            const auto began = std::chrono::steady_clock::now();
            for (int round = 0; round < Rounds; ++round)
            {
                typeText(L"e");
                Press(VK_RIGHT);
                Press(VK_LEFT);
                Check(!Press(VK_ESCAPE) && state_.SearchText().empty() && search_->HasKeyboardFocus(),
                      "Each quick turn leaves an empty, focused search.");
            }
            std::cout << "Search keyboard stress: " << Rounds << " turns "
                      << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count()
                      << " ms" << std::endl;
        }
        // Replaces the search text as a user would: select all, type.
        void Type(const std::wstring_view value)
        {
            InputState input;
            Check(search_->HasKeyboardFocus(), "The box has the keyboard whenever nothing covers the screen.");
            InputStateTestAccess::Text(input, {TextInputEvent::EditKey{'A', true, false, false}});
            InputStateTestAccess::Text(input, {TextInputEvent::EditKey{VK_BACK, false, false, false}});
            for (const wchar_t unit : value)
                InputStateTestAccess::Text(input, {TextInputEvent::Character{static_cast<char32_t>(unit)}});
            Check(!view_->Update(input, 0), "Typing must not issue scene commands.");
        }
        // Short target stress: 100 rounds of typing past the 1,000-unit limit and clearing, in the real view.
        void StressSearch()
        {
            using Clock = std::chrono::steady_clock;
            constexpr int Rounds = 100;
            constexpr std::size_t Typed = 1100;
            std::vector<double> milliseconds;
            for (int round = 0; round < Rounds; ++round)
            {
                const auto start = Clock::now();
                InputState input;
                Check(search_->HasKeyboardFocus(), "The box has the keyboard whenever nothing covers the screen.");
                for (std::size_t unit = 0; unit < Typed; ++unit)
                    InputStateTestAccess::Text(input, {TextInputEvent::Character{U'a' + static_cast<char32_t>(unit % 26)}});
                static_cast<void>(view_->Update(input, 0));
                Check(search_->Text().size() == MaximumDrawnTextUnits && state_.SearchText().size() == MaximumDrawnTextUnits,
                      "Typing past the limit stops at 1,000 units in the field and the search.");
                input = {};
                InputStateTestAccess::Text(input, {TextInputEvent::EditKey{'A', true, false, false}});
                InputStateTestAccess::Text(input, {TextInputEvent::EditKey{VK_BACK, false, false, false}});
                static_cast<void>(view_->Update(input, 0));
                Check(search_->Text().empty() && state_.SearchText().empty(), "Clearing empties the field and the search.");
                milliseconds.push_back(std::chrono::duration<double, std::milli>(Clock::now() - start).count());
            }
            std::ranges::sort(milliseconds);
            std::cout << "Search stress: " << Rounds << " rounds of " << Typed << " typed units and a clear, median "
                      << milliseconds[milliseconds.size() / 2] << " ms, slowest " << milliseconds.back() << " ms" << std::endl;
            Check(milliseconds.back() < milliseconds[milliseconds.size() / 2] * 10 + 50,
                  "No round of the search stress stalls.");
        }
        static std::vector<HWND> edits(HWND parent)
        {
            std::vector<HWND> fields;
            HWND edit{};
            while ((edit = FindWindowExW(parent, edit, L"EDIT", nullptr)) != nullptr)
                if ((GetWindowLongPtrW(edit, GWL_STYLE) & WS_VISIBLE) != 0) fields.push_back(edit);
            return fields;
        }
        void TestFilters()
        {
            auto *canvas = visuals_.FindCanvas(1);
            if (!canvas) throw std::runtime_error("Filter Canvas missing.");
            InputState input;
            const auto clickNode = [&](Visual2DNode *node)
            {
                if (!node) throw std::runtime_error("Filter widget missing.");
                const auto bounds = node->BoundsInCanvas();
                Visual2DInputRouter router;
                PointerInput pointer{};
                pointer.available = true;
                pointer.position = {bounds.x + bounds.width / 2, bounds.y + bounds.height / 2};
                pointer.leftButtonDown = pointer.leftButtonPressed = true;
                router.Process(*canvas, pointer);
                pointer.leftButtonDown = pointer.leftButtonPressed = false;
                pointer.leftButtonReleased = true;
                router.Process(*canvas, pointer);
                Check(!view_->Update(input, 0), "Filter buttons never launch or leave the scene.");
            };
            const auto click = [&](std::string_view name) { clickNode(Find(canvas->Root(), name)); };
            // The visible, enabled engine fields whose node name holds part, in name order.
            const auto fieldsOf = [&](std::string_view part)
            {
                std::vector<TextFieldComponent *> found;
                std::vector<Visual2DNode *> pending{&canvas->Root()};
                while (!pending.empty())
                {
                    Visual2DNode *node = pending.back();
                    pending.pop_back();
                    for (const auto &child : node->Children())
                        pending.push_back(child.get());
                    auto *field = node->GetComponent<TextFieldComponent>();
                    const bool named = node->Parent() && node->Parent()->Name().find(part) != std::string::npos;
                    const bool usable = Shown(*node) && node->IsEnabled();
                    if (field && named && usable)
                        found.push_back(field);
                }
                std::ranges::sort(found, [](const TextFieldComponent *left, const TextFieldComponent *right) {
                    return FieldNumber(left->Owner()) < FieldNumber(right->Owner());
                });
                return found;
            };
            const auto edits = [&] { return fieldsOf("Filter.Field."); };
            // A press and a release on the field through the view, so its keyboard router focuses it.
            const auto focusField = [&](TextFieldComponent &field)
            {
                const auto bounds = field.Owner().BoundsInCanvas();
                const auto pixel = canvas->MapToScreen({bounds.x + bounds.width / 2, bounds.y + bounds.height / 2});
                InputState press;
                InputStateTestAccess::Pixel(press, pixel);
                InputStateTestAccess::Button(press, true);
                static_cast<void>(view_->Update(press, 0));
                InputState release;
                InputStateTestAccess::Pixel(release, pixel);
                InputStateTestAccess::Button(release, false);
                static_cast<void>(view_->Update(release, 0));
                Check(field.HasKeyboardFocus(), "A press on a field focuses it.");
            };
            Type(L"");
            input = {};
            InputStateTestAccess::Text(input, {TextInputEvent::EditKey{VK_RETURN, false, false, false}});
            static_cast<void>(view_->Update(input, 0));
            input = {};
            click("FilterButton");
            auto fields = fieldsOf("SongFilter.Field.");
            Check(fields.size() == 9 && !search_->HasKeyboardFocus(),
                  "Filter shows its fields and leaves uncalculated difficulty disabled.");
            auto *overlay = Find(canvas->Root(), "SongFilter.Overlay");
            if (!overlay) throw std::runtime_error("Filter overlay missing.");
            fields[0]->SetText(L"100");
            fields[1]->SetText(L"150");
            fields[2]->SetText(L"140");
            static_cast<void>(view_->Update(input, 0));
            Check(state_.VisibleSongs().size() == 2 && !state_.Filter().IsActive(), "Editing leaves the committed filter unchanged.");
            focusField(*fields[0]);
            input = {};
            InputStateTestAccess::Text(input, {TextInputEvent::CompositionUpdate{L"ㅎ", 1, 0, 0}});
            InputStateTestAccess::Key(input, VK_RETURN, true);
            Check(!view_->Update(input, 0) && overlay->IsVisible(),
                  "IME confirmation does not apply filters or launch gameplay.");
            input = {};
            InputStateTestAccess::Text(input, {TextInputEvent::CompositionUpdate{}});
            InputStateTestAccess::Text(input, {TextInputEvent::CompositionEnd{}});
            static_cast<void>(view_->Update(input, 0));
            input = {};
            InputStateTestAccess::Text(input, {TextInputEvent::EditKey{VK_RETURN, false, false, false}});
            Check(!view_->Update(input, 0) && !overlay->IsVisible() &&
                      state_.VisibleSongs() == std::vector<std::size_t>{0},
                  "Enter in a field commits inclusive note/BPM AND bounds without leaking to gameplay.");
            input = {};
            Check(edits().empty() && state_.Catalog().songs.size() == 2, "Apply closes the fields and preserves the original catalog.");
            click("FilterButton");
            click("SongFilter.Reset");
            click("SongFilter.Close");
            Check(state_.Filter().IsActive() && state_.VisibleSongs().size() == 1, "Closing a reset draft cancels it.");
            click("FilterButton");
            fields = fieldsOf("SongFilter.Field.");
            Check(fields.size() == 9, "Reopen the fields.");
            fields[0]->SetText(L"200");
            fields[1]->SetText(L"100");
            click("SongFilter.Apply");
            Check(overlay->IsVisible() && state_.Filter().notes.minimum == 100,
                  "Invalid reversed bounds keep the panel open and preserve committed conditions.");
            click("SongFilter.Reset");
            click("SongFilter.Apply");
            Check(!state_.Filter().IsActive() && state_.VisibleSongs().size() == 2, "Reset plus Apply restores all songs.");
            click("FilterButton");
            click("SongFilter.Mode");
            input = {};
            // The open list has the keyboard, so the window reports the key to it as a text event as well.
            InputStateTestAccess::Key(input, VK_ESCAPE, true);
            InputStateTestAccess::Text(input, {TextInputEvent::EditKey{VK_ESCAPE, false, false, false}});
            Check(!view_->Update(input, 0) && overlay->IsVisible(),
                  "Escape first closes the open mode list and does not reach the filter behind it.");
            input = {};
            InputStateTestAccess::Key(input, VK_ESCAPE, true);
            Check(!view_->Update(input, 0) && !overlay->IsVisible(), "Filter Escape is modal and never leaves the scene.");
            input = {};
            click("FilterButton");
            view_->SetVisible(false);
            Check(edits().empty() && !overlay->IsVisible(), "Hiding the scene closes the filter and hides every native field.");
            view_->SetVisible(true);
            Check(edits().empty(), "Returning to the scene reopens no native field.");
            click("Favorites.Manage");
            Check(edits().empty(), "Favorite management hides native search and numeric fields.");
            input = {};
            InputStateTestAccess::Key(input, VK_LCONTROL, true);
            InputStateTestAccess::Key(input, 'O', true);
            Check(!view_->Update(input, 0), "Favorites consumes background options shortcuts.");
            input = {};
            InputStateTestAccess::Key(input, VK_ESCAPE, true);
            Check(!view_->Update(input, 0) && edits().empty(),
                  "Favorite Escape closes only its modal.");
            Type(L"angel");
            input = {};
            InputStateTestAccess::Text(input, {TextInputEvent::EditKey{VK_RETURN, false, false, false}});
            static_cast<void>(view_->Update(input, 0));
            input = {};
            const auto selected = state_.FocusedPosition(), pattern = state_.PatternIndex();
            const auto visible = state_.VisibleSongs();
            click("RecordQuery");
            auto *recordFilter = Find(canvas->Root(), "RecordFilter.Overlay");
            if (!recordFilter) throw std::runtime_error("Record filter overlay missing.");
            fields = fieldsOf("RecordFilter.Field.");
            Check(recordFilter && recordFilter->IsVisible() && fields.size() == 9,
                  "Record filters own a separate panel with number fields.");
            fields[0]->SetText(L"70"); fields[1]->SetText(L"60");
            click("RecordFilter.Apply");
            Check(recordFilter->IsVisible(), "Reversed record bounds are rejected without closing the draft.");
            fields[0]->SetText(L"60"); fields[1]->SetText(L"70");
            focusField(*fields[0]);
            input = {};
            InputStateTestAccess::Text(input, {TextInputEvent::CompositionUpdate{L"ㅎ", 1, 0, 0}});
            InputStateTestAccess::Key(input, VK_RETURN, true);
            Check(!view_->Update(input, 0) && recordFilter->IsVisible(),
                  "IME Enter cannot apply a record filter or launch gameplay.");
            input = {};
            InputStateTestAccess::Text(input, {TextInputEvent::CompositionUpdate{}});
            InputStateTestAccess::Text(input, {TextInputEvent::CompositionEnd{}});
            static_cast<void>(view_->Update(input, 0));
            input = {};
            for (const auto key : {VK_RIGHT, VK_DOWN, VK_SPACE, static_cast<int>('O')})
            {
                input = {};
                InputStateTestAccess::Key(input, VK_LCONTROL, true);
                InputStateTestAccess::Key(input, static_cast<std::uint16_t>(key), true);
                Check(!view_->Update(input, 0) && recordFilter->IsVisible(),
                      "Record filtering consumes background shortcuts and navigation.");
            }
            input = {};
            InputStateTestAccess::Text(input, {TextInputEvent::EditKey{VK_RETURN, false, false, false}});
            Check(!view_->Update(input, 0) && !recordFilter->IsVisible() && edits().empty(),
                  "Enter in a field applies record conditions and closes its fields.");
            input = {};
            Check(state_.SearchText() == L"angel" && state_.VisibleSongs() == visible &&
                  state_.FocusedPosition() == selected,
                  "Record filtering preserves the search, visible songs and selected chart.");
            Check(state_.PatternIndex() == pattern,
                  "Record filtering preserves the search, visible songs and selected chart.");
            click("RecordQuery");
            fields = fieldsOf("RecordFilter.Field.");
            Check(fields[0]->Text() == L"60", "Reopen restores applied record conditions.");
            fields[0]->SetText(L"65");
            click("RecordFilter.Close");
            click("RecordQuery");
            fields = fieldsOf("RecordFilter.Field.");
            Check(fields[0]->Text() == L"60", "Close discards the pending record filter edit.");
            canvas->Update(0.0); // A frame passes before the click: the tab groups lay out at their placed size.
            clickNode(ui_kit::TabsOf(*Find(canvas->Root(), "RecordFilter.Choice.0.Tabs")).TabNode(1));
            Check(fieldsOf("RecordFilter.Field.").size() == 9 && recordFilter->IsVisible(),
                  "Any/On/Off tabs choose in place beside the fields.");
            input = {};
            InputStateTestAccess::Key(input, VK_ESCAPE, true);
            Check(!view_->Update(input, 0) && !recordFilter->IsVisible(),
                  "Record Escape returns to song selection without leaving it.");
            input = {};
            click("RecordQuery");
            view_->SetVisible(false);
            Check(edits().empty() && !recordFilter->IsVisible(), "Scene hiding closes the record modal and all editors.");
            view_->SetVisible(true);
            Check(edits().empty(), "Scene return does not reopen a record draft.");
        }
        bool Update(const UpdateContext &context) override
        {
            Check(context.totalSeconds < 10,
                  "Native search test completes promptly: the selected chart's preview is shown in the real renderer.");
            visuals_.Update(context.deltaSeconds);
            if (report_.rendered)
            {
                auto *canvas = visuals_.FindCanvas(1);
                if (!canvas) throw std::runtime_error("Rendered metadata Canvas missing.");
                auto *title = Find(canvas->Root(), "SelectedSong");
                if (!title) throw std::runtime_error("Rendered metadata title missing.");
                const auto *caption = title->GetComponent<TextVisualComponent>();
                Check(caption && caption->Text() == L"Angel Dream",
                      "The real renderer shows the representative title on one line.");
                auto *card = Find(canvas->Root(), "Song.0");
                Check(card && !Find(*card, "Thumbnail"), "The real renderer must not create song-list artwork.");
                // The renderer reads the picture on its worker and the jacket takes it once it is read: the view goes
                // on for the frames that takes (the time limit above ends a run in which it never comes).
                const InputState idle;
                static_cast<void>(view_->Update(idle, context.deltaSeconds));
                auto *preview = Find(canvas->Root(), "PreviewImage");
                const auto *sprite = preview ? preview->GetComponent<SpriteVisualComponent>() : nullptr;
                report_.measured =
                    sprite && sprite->Style().normalImage && visuals_.GetImageSize(sprite->Style().normalImage).has_value();
            }
            return !report_.measured;
        }
        void Render(const RenderContext &context) override
        {
            visuals_.Render(context);
            report_.rendered = true;
        }
        void OnResize(std::uint32_t width, std::uint32_t height) override
        {
            visuals_.OnResize(width, height);
            if (view_) view_->OnResize(width, height);
        }
        void Shutdown() noexcept override
        {
            if (view_) view_->Shutdown();
            view_.reset();
            report_.cleaned = visuals_.CanvasCount() == 0;
            // The engine ends its renderer after this, before it destroys the client: the manager lets it go now.
            visuals_.Shutdown();
        }
      private:
        Report &report_;
        // The search field's component, in the view's Canvas; Shutdown removes the Canvas after the last use.
        TextFieldComponent *search_{};
        ScreenVisual2DManager visuals_;
        SongSelectionState state_;
        // The fixture's own assets, fonts and skin selection, lent to the texts, options and view; declared before
        // them.
        const BuiltInAssets assets_ = InstallTestAssets();
        const UiFonts fonts_{assets_};
        const UiTheme theme_{fonts_};
        TextCatalog texts_{assets_};
        OptionSettings options_{"build/native-search-unused.ini", assets_};
        SkinSetSelection skin_{assets_};
        std::unique_ptr<MusicSelectView> view_;
    };
}
namespace
{
    // Counts what the fields ask of the window; its clipboard holds a test string, never the user's.
    class StressHost final : public ITextInputHost
    {
      public:
        int activations{}, deactivations{};
        std::optional<std::wstring> clipboard;
        void Activate() noexcept override { ++activations; }
        void Deactivate() noexcept override { ++deactivations; }
        void CancelComposition() noexcept override {}
        void SetCompositionArea(TextInputArea) noexcept override {}
        std::optional<std::wstring> ReadClipboardText() override { return clipboard; }
        bool WriteClipboardText(std::wstring_view) noexcept override { return true; }
        std::optional<double> CaretBlinkSeconds() const noexcept override { return DefaultCaretBlinkSeconds; }
        DoubleClickSettings DoubleClick() const noexcept override { return {}; }
    };

    // A 1 MiB paste into a full field and 10,000 focus moves between two fields.
    void StressFieldsWithoutWindow()
    {
        using Clock = std::chrono::steady_clock;
        Visual2DCanvas canvas;
        auto &first = CreateTextField(canvas.Root(), {0, 0, 300, 40}, {}, {}, "First");
        auto &second = CreateTextField(canvas.Root(), {0, 100, 300, 40}, {}, {}, "Second");
        Visual2DKeyboardRouter router;
        StressHost host;
        auto &field = *first.GetComponent<TextFieldComponent>();
        field.SetText(std::wstring(MaximumDrawnTextUnits - 10, L'x'));
        static_cast<void>(router.Focus(canvas, first.Id(), &host));
        host.clipboard = std::wstring(512 * 1024, L'y'); // 1 MiB of UTF-16.
        const TextInputEvent paste{TextInputEvent::EditKey{'V', true, false, false}};
        const KeyboardCanvas entry{&canvas, nullptr, {}};
        const auto start = Clock::now();
        static_cast<void>(router.Process({&entry, 1}, {{&paste, 1}, &host}));
        const double pasteMilliseconds = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        Check(field.Text().size() == MaximumDrawnTextUnits, "A 1 MiB paste is cut at 1,000 units.");
        constexpr int Moves = 10000;
        const auto moving = Clock::now();
        for (int move = 0; move < Moves; ++move)
            static_cast<void>(router.Focus(canvas, (move % 2 == 0 ? second : first).Id(), &host));
        const double moveMilliseconds = std::chrono::duration<double, std::milli>(Clock::now() - moving).count();
        router.Blur();
        static_cast<void>(canvas.TakeActions());
        Check(host.activations == 1 && host.deactivations == 1 && !router.HasFocus(),
              "Focus moves keep the IME attached once and release it once.");
        std::cout << "Field stress: 1 MiB paste " << pasteMilliseconds << " ms, " << Moves << " focus moves "
                  << moveMilliseconds << " ms" << std::endl;
    }
} // namespace

void TestNativeSongSearch()
{
    StressFieldsWithoutWindow();
    Report report;
    Check(Run(std::make_unique<SearchClient>(report)) == 0 && report.tested && report.rendered,
          "Native search integration and shutdown must pass.");
    Check(report.measured && report.cleaned, "Native search integration and shutdown must pass.");
}
