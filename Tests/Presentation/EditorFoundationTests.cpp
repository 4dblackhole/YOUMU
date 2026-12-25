#include "EditorFoundationTests.h"
#include "../ChartFixtures.h"
#include "AudioResults.h"
#include "CanvasQueries.h"
#include "DrawPacketQueries.h"
#include "Editing/ChartEditor.h"
#include "EditorScene/Submodules/EditorForm.h"
#include "EditorScene/Submodules/EditorLayout.h"
#include "EditorScene/Submodules/Modes/Taiko/TaikoEditorLayout.h"
#include "EditorScene/Submodules/EditorModeForm.h"
#include "EditorScene/Submodules/EditorNodes.h"
#include "EditorScene/Submodules/EditorShell.h"
#include "EditorScene/Submodules/EditorStage.h"
#include "EditorScene/Submodules/EditorSupport.h"
#include "EditorScene/Submodules/EditorTextFields.h"
#include "EditorScene/Submodules/EditorTransport.h"
#include "EditorScene/Submodules/EditorView.h"
#include "EditorScene/Submodules/Modes/EditorModeFactory.h"
#include "EditorScene/Submodules/Tabs/EditorComposeTab.h"
#include "EditorScene/Submodules/Tabs/EditorPreviewPane.h"
#include "Parsing/ChartParser.h"
#include "Presentation/DisplayText.h"
#include "Presentation/UiKit.h"
#include "QuietTextHost.h"
#include "ScopedTestFolder.h"
#include "TestAssets.h"
#include "Utf8/Utf8.h"
#include "TestAudioMiddleware.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <crtdbg.h>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <regex>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <tuple>
#include <variant>
#include <vector>

using namespace PhantomCore;

namespace
{
    void Check(const bool value, const char *message)
    {
        if (!value)
            throw std::runtime_error(message);
    }

    // A renderer that registers every image at one size, so the theme can read skin pictures.
    class SizedRenderer final : public Visual2DRenderSystem
    {
      public:
        std::variant<ImageHandle, std::string> LoadImageFile(const std::filesystem::path &, ImageFit) override
        {
            return ImageHandle{++loaded};
        }
        std::optional<Size> GetImageSize(ImageHandle) const noexcept override { return Size{96, 96}; }
        void SubmitScreen(const Visual2DCanvas &, const RenderContext &, Point, std::uint32_t) override {}
        void SubmitPlane(const Visual2DCanvas &, const RenderContext &, const Float4x4 &, Size, const Float4x4 &) override {}
        std::variant<RenderTargetTextureHandle, std::string> CreateCanvasRenderTarget(std::uint32_t,
                                                                                      std::uint32_t) override
        {
            return {};
        }
        void RenderToTexture(const Visual2DCanvas &, const RenderTargetTextureHandle &, const RenderContext &) override {}
        std::uint64_t loaded{};
    };

    // The editor's state and screen the form's commands are lent (EditorActionContext).
    struct EditorUnderTest
    {
        SkinSetSelection skin;
        EditorWorkspace state;
        ChartLoadWorkers workers; // Before the view, which borrows them.
        EditorView view;

        EditorUnderTest(const BuiltInAssets &assets, ScreenVisual2DManager &visuals, TextCatalog &texts,
                        const UiTheme &theme, std::unique_ptr<IEditorDocument> document = MakeEditorPtr(Pattern()))
            : skin(assets), state(skin, CreateEditorMode("Taiko"), std::move(document)),
              view(visuals, state, texts, skin, theme, workers)
        {
        }
        static PatternDocument Pattern()
        {
            PatternDocument pattern;
            pattern.mode = "Taiko";
            pattern.baseBpm = 120;
            return pattern;
        }
    };

    [[nodiscard]] TextFieldComponent &FieldOf(EditorForm &form, const EditorForm::Id id)
    {
        Visual2DNode *node = form.Node(id);
        Check(node != nullptr, "A declared control has a node.");
        return *node->GetComponent<TextFieldComponent>();
    }

    [[nodiscard]] Action ActionOf(EditorForm &form, const EditorForm::Id id, Action::Change change)
    {
        return Action{form.Node(id)->Id(), std::move(change), 0};
    }

    // Each change function raises its own part and leaves the others; the old full request raises all.
    void TestRevisions(EditorWorkspace &state)
    {
        const auto snapshot = [&state] {
            std::vector<std::uint64_t> values;
            for (std::size_t part = 0; part < static_cast<std::size_t>(EditorChange::Count); ++part)
                values.push_back(state.Revisions().Of(static_cast<EditorChange>(part)));
            return values;
        };
        const auto raises = [&](const char *name, const std::vector<EditorChange> &expected, const auto &change) {
            const auto before = snapshot();
            change();
            const auto after = snapshot();
            for (std::size_t part = 0; part < before.size(); ++part)
            {
                const bool wanted = std::ranges::find(expected, static_cast<EditorChange>(part)) != expected.end();
                if (wanted != (after[part] > before[part]))
                    throw std::runtime_error(std::string("Revisions: ") + name + " raised the wrong parts.");
            }
        };
        raises("Seek", {EditorChange::Time}, [&] { static_cast<void>(state.Seek(500)); });
        raises("SelectTool", {EditorChange::Mode}, [&] { state.SelectTool(1); });
        raises("SetDivision", {EditorChange::Score}, [&] { static_cast<void>(state.SetDivision(8)); });
        raises("SetStatus", {EditorChange::Status}, [&] { state.SetStatus(EditorMessage::Literal("Probe")); });
        // Changing the tab, the panel or the view also ends the mode's interaction (its tool menu, a drag).
        raises("SelectTab", {EditorChange::Layout, EditorChange::Mode}, [&] { state.SelectTab(EditorTab::Metadata); });
        raises("SelectTab back", {EditorChange::Layout, EditorChange::Mode},
               [&] { state.SelectTab(EditorTab::Compose); });
        raises("SetPlaybackRate", {EditorChange::Transport, EditorChange::Time},
               [&] { Check(!state.SetPlaybackRate(1.5), "A rate goes in without audio."); });
        raises("SelectTimingPosition", {EditorChange::Forms, EditorChange::Layout, EditorChange::Mode},
               [&] { state.SelectTimingPosition({2, {}}); });
        raises("ScrollList", {EditorChange::Lists}, [&] { state.ScrollList(1, 5); });
        raises("ClosePanel", {EditorChange::Layout}, [&] { state.ClosePanel(); });
        raises("ShowView", {EditorChange::Layout}, [&] { state.ShowView(ComposeView::Realtime); });
        raises("ToggleMetronome", {EditorChange::Transport}, [&] { state.ToggleMetronome(); });
        raises("ZoomAudioIn", {EditorChange::Transport}, [&] { state.ZoomAudioIn(); });
        raises("ZoomAudioOut", {EditorChange::Transport}, [&] { state.ZoomAudioOut(); });
        raises("EditTimingForm", {EditorChange::Forms}, [&] { state.EditTimingForm([](auto &) {}); });
        raises("AddNote", {EditorChange::Document, EditorChange::Selection},
               [&] { Check(!state.AddNote({1, {}}, 1), "A note goes in."); });
        // Undo also ends the mode's interaction and the selection of the edited lists.
        raises("Undo", {EditorChange::Document, EditorChange::Selection, EditorChange::Mode}, [&] { state.Undo(); });
        std::vector<EditorChange> every;
        for (std::size_t part = 0; part < static_cast<std::size_t>(EditorChange::Count); ++part)
            every.push_back(static_cast<EditorChange>(part));
        raises("RequestRebuild", every, [&] { state.RequestRebuild(); });
        EditorRevisions guarded;
        guarded.Raise(EditorChange::Count);
        Check(guarded.Of(EditorChange::Count) == 0 && guarded.Of(EditorChange::Document) == 0,
              "Count names no part: raising it changes nothing and it reads 0.");
        std::cout << "Editor revisions: each change raises its own part passed." << std::endl;
    }

    // A field's rules through the form: a refused commit keeps the text, a fixed one goes in, Escape brings the
    // document's value back, the document's value waits while the field is typed in, leaving the field commits, and
    // a disabled field takes no focus.
    void TestFormField(const UiTheme &theme, const EditorActionContext &context)
    {
        QuietTextHost host;
        Visual2DCanvas canvas;
        auto &parent = canvas.Root().CreateChild("Form");
        parent.SetBounds({0, 0, 800, 600});
        EditorForm form{theme, parent};
        std::vector<std::string> taken;
        const auto id =
            form.Field({10, 40, 200, 30}, L"Name", false,
                       [&taken](const EditorActionContext &, const std::string &typed) -> std::optional<EditorMessage>
                       {
                           if (typed == "bad")
                               return EditorMessage::Literal("Refused.");
                           taken.push_back(typed);
                           return std::nullopt;
                       });
        Check(form.Count() == 1 && parent.Children().size() == 2, "A field and its caption are two nodes.");
        // The field's box takes the rect; the text sits inset in it.
        const Rect bounds = parent.Children()[0]->Bounds();
        Check(bounds.x == 10 && bounds.y == 600 - 40 - 30 && bounds.width == 200,
              "A form rect from the top-left lands in the parent's own coordinates.");
        const Rect fieldBounds = form.Node(id)->Bounds();
        Check(form.Node(id)->Parent() == parent.Children()[0].get() && fieldBounds.x == 0 && fieldBounds.width == 200,
              "The field covers its box, so a press anywhere in the box takes the keyboard.");
        Check(theme.EditorField(false).horizontalPadding == 6, "The field's text sits inset in its box.");
        TextFieldComponent &field = FieldOf(form, id);
        form.SetText(id, L"one");
        Check(field.Text() == L"one", "A field shows the document's value.");

        field.SetText(L"bad");
        auto answer = form.Handle(ActionOf(form, id, Action::TextSubmitted{}), context);
        Check(answer.handled && answer.refused == EditorMessage::Literal("Refused."), "A refused commit says why.");
        Check(taken.empty() && field.Text() == L"bad", "A refused commit keeps the text for correction.");
        field.SetText(L"good");
        answer = form.Handle(ActionOf(form, id, Action::TextSubmitted{}), context);
        Check(answer.handled && !answer.refused && taken == std::vector<std::string>{"good"},
              "The corrected text commits.");
        answer = form.Handle(ActionOf(form, id, Action::TextSubmitted{}), context);
        Check(taken.size() == 1, "Enter again without a change commits nothing.");
        form.SetText(id, L"good");

        field.SetText(L"zzz");
        answer = form.Handle(ActionOf(form, id, Action::TextCanceled{}), context);
        Check(answer.handled && field.Text() == L"good" && taken.size() == 1,
              "Escape brings the document's value back without a commit.");

        Visual2DKeyboardRouter keyboard;
        Check(keyboard.Focus(canvas, form.Node(id)->Id(), &host), "The field takes the focus.");
        Check(form.Editing(), "A focused field is being typed in.");
        form.SetText(id, L"other");
        Check(field.Text() == L"good", "The document's value waits while the field has the focus.");
        const std::vector<TextInputEvent> events{{TextInputEvent::Character{U'q'}}};
        const KeyboardCanvas entry{&canvas, nullptr, {}};
        static_cast<void>(keyboard.Process({&entry, 1}, {events, &host}));
        const std::wstring typed{field.Text()};
        Check(typed != L"good", "A character goes into the focused field.");
        Check(!form.Update(context) && taken.size() == 1, "Typing commits nothing while the focus stays.");
        keyboard.Blur();
        Check(!form.Update(context) && taken.size() == 2 && taken.back() == utf8::ToUtf8Lossy(typed),
              "The field commits what was typed when the focus leaves.");
        Check(!form.Editing(), "No field is typed in after the focus left.");
        form.SetText(id, L"third");
        Check(field.Text() == L"third", "The document's value shows again once the field is left.");

        form.SetEnabled(id, false);
        Check(!keyboard.Focus(canvas, form.Node(id)->Id(), &host), "A disabled field takes no focus.");
        Check(parent.Children()[0]->GetComponent<SpriteVisualComponent>()->Style().normal.alpha ==
                  theme.Editor().fieldDisabled.alpha,
              "A disabled field's box shows it.");
        form.SetVisible(id, false);
        Check(!form.Node(id)->IsVisible() && !parent.Children()[1]->IsVisible(), "Hiding a field hides its caption.");
        form.Place(id, {20, 100, 100, 24});
        Check(parent.Children()[0]->Bounds().y == 600 - 100 - 24 && parent.Children()[1]->Bounds().y == 600 - 82 - 16,
              "Place moves a field and its caption above it.");
        Check(!form.Handle(Action{~NodeId{}, Action::Clicked{}, 0}, context).handled,
              "An action of another node is not the form's.");
        form.Reset();
        Check(form.Count() == 0 && parent.Children().empty(), "Reset removes every node.");
        std::cout << "Editor form field: refuse, fix, Escape, focus wait, commit on leave, disabled passed." << std::endl;
    }

    // A commit that declares the form again (Reset and the same field anew) runs to its end on its own copy: the old
    // id names nothing after it, a refusal is still reported, and Update stops its walk.
    void TestFormReentry(const UiTheme &theme, const EditorActionContext &context)
    {
        QuietTextHost host;
        Visual2DCanvas canvas;
        auto &parent = canvas.Root().CreateChild("Form");
        parent.SetBounds({0, 0, 800, 600});
        EditorForm form{theme, parent};
        std::vector<std::string> taken;
        int declarations = 0;
        EditorForm::Id id{};
        std::function<void()> declare;
        const EditorFieldCommit commit = [&](const EditorActionContext &,
                                             const std::string &typed) -> std::optional<EditorMessage>
        {
            taken.push_back(typed);
            declare();
            return typed == "bad" ? std::optional{EditorMessage::Literal("Refused.")} : std::nullopt;
        };
        declare = [&] {
            form.Reset();
            id = form.Field({10, 40, 200, 30}, L"Name", false, commit);
            ++declarations;
        };
        declare();
        const EditorForm::Id first = id;
        FieldOf(form, id).SetText(L"good");
        auto answer = form.Handle(ActionOf(form, id, Action::TextSubmitted{}), context);
        Check(answer.handled && !answer.refused && taken == std::vector<std::string>{"good"} && declarations == 2,
              "An Enter commit that declares the form again runs to its end.");
        Check(form.Count() == 1 && form.Node(first) == nullptr && form.Node(id) != nullptr,
              "After the form is declared again the old id names nothing.");
        form.SetText(first, L"stale");
        Check(FieldOf(form, id).Text().empty(), "An old id does not reach the new field.");
        FieldOf(form, id).SetText(L"bad");
        answer = form.Handle(ActionOf(form, id, Action::TextSubmitted{}), context);
        Check(answer.refused == EditorMessage::Literal("Refused.") && taken.size() == 2,
              "A refusal from a commit that declared the form is reported.");

        Visual2DKeyboardRouter keyboard;
        Check(keyboard.Focus(canvas, form.Node(id)->Id(), &host), "The new field takes the focus.");
        const std::vector<TextInputEvent> events{{TextInputEvent::Character{U'x'}}};
        const KeyboardCanvas entry{&canvas, nullptr, {}};
        static_cast<void>(keyboard.Process({&entry, 1}, {events, &host}));
        static_cast<void>(form.Update(context));
        keyboard.Blur();
        static_cast<void>(form.Update(context));
        Check(taken.size() == 3 && declarations == 4, "A commit on leaving that declares the form again ends the walk.");
        form.Reset();
        std::cout << "Editor form re-entry: Enter and leave commits that declare the form again passed." << std::endl;
    }

    // Leaving a field by hiding or removing it commits what was typed, as leaving it with the pointer does; the view's
    // fields keep the same rule for a field a build no longer declares.
    void TestLeaveRules(const UiTheme &theme, const EditorActionContext &context)
    {
        QuietTextHost host;
        Visual2DCanvas canvas;
        auto &parent = canvas.Root().CreateChild("Form");
        parent.SetBounds({0, 0, 800, 600});
        EditorForm form{theme, parent};
        std::vector<std::string> taken;
        const EditorFieldCommit keep = [&taken](const EditorActionContext &,
                                                const std::string &typed) -> std::optional<EditorMessage>
        {
            taken.push_back(typed);
            return std::nullopt;
        };
        Visual2DKeyboardRouter keyboard;
        const KeyboardCanvas entry{&canvas, nullptr, {}};
        const auto type = [&](const char32_t character) {
            const std::vector<TextInputEvent> events{{TextInputEvent::Character{character}}};
            static_cast<void>(keyboard.Process({&entry, 1}, {events, &host}));
        };
        const auto route = [&] { static_cast<void>(keyboard.Process({&entry, 1}, {{}, &host})); };

        auto id = form.Field({10, 40, 200, 30}, L"", false, keep);
        Check(keyboard.Focus(canvas, form.Node(id)->Id(), &host), "The field takes the focus.");
        type(U'h');
        static_cast<void>(form.Update(context));
        form.SetVisible(id, false);
        route();
        static_cast<void>(form.Update(context));
        Check(taken == std::vector<std::string>{"h"}, "A field hidden while typed in commits what was typed.");

        form.Reset();
        id = form.Field({10, 40, 200, 30}, L"", false, keep);
        Check(keyboard.Focus(canvas, form.Node(id)->Id(), &host), "The new field takes the focus.");
        type(U'r');
        form.Reset();
        route();
        Check(taken.size() == 1, "Removing a field commits nothing yet.");
        static_cast<void>(form.Update(context));
        Check(taken.size() == 2 && taken.back() == "r", "A field removed while typed in commits at the next Update.");

        // A label keeps the faces it was declared with when its text changes.
        const TextFont number = theme.Fonts().NumberMedium();
        const auto label = form.Label({0, 0, 100, 20}, L"120", {{number, {}}, 14, 400, {1, 1, 1, 1}});
        form.SetText(label, L"\uD55C");
        Check(form.Node(label)->GetComponent<TextVisualComponent>()->Font() == number,
              "A label keeps its declared face for new text.");
        form.Reset();

        // The view's fields: a field a build no longer declares commits what was typed in it.
        auto &fieldsNode = canvas.Root().CreateChild("Fields");
        EditorTextFields fields{theme};
        fields.Initialize(fieldsNode, &host);
        std::vector<std::string> declaredTaken;
        const auto declareName = [&] {
            fields.Begin();
            fields.Declare(
                "Name", {0, 0, 200, 30}, L"",
                [&declaredTaken](const EditorActionContext &, const std::string &typed) -> std::optional<EditorMessage>
                {
                    declaredTaken.push_back(typed);
                    return std::nullopt;
                },
                false);
            fields.End();
        };
        declareName();
        Check(keyboard.Focus(canvas, fieldsNode.Children()[0]->Id(), &host), "The view's field takes the focus.");
        type(U'v');
        static_cast<void>(fields.Update(context));
        fields.Begin();
        fields.End();
        route();
        static_cast<void>(fields.Update(context));
        Check(declaredTaken == std::vector<std::string>{"v"}, "A view field hidden by a build commits what was typed.");
        fields.Shutdown();
        std::cout << "Editor leave rules: hide, remove, label faces and undeclared view fields passed." << std::endl;
    }

    // Declares one of each control and returns their ids.
    // Allocations this thread makes while the hook is set (Debug CRT); other threads' do not count.
    // style-allow(global-mutable): the CRT hook is a plain function, so its count lives here.
    thread_local long threadAllocations = 0;
    int CountAllocation(const int type, void *, std::size_t, int, long, const unsigned char *, int)
    {
        if (type == _HOOK_ALLOC)
            ++threadAllocations;
        return TRUE;
    }

    // A number field's commit: other text is refused with its reason, a number goes to the workspace, and making the
    // commit allocates nothing (it holds one function pointer).
    // Editor messages are keys with arguments read from the text table when shown; chart and system reasons are text
    // as given. Every key the editor's code names is in the table, so no refusal shows as an empty status line.
    void TestEditorMessages(const TextCatalog &texts)
    {
        const auto shown = [&texts](const EditorMessage &message) { return message.Show(texts); };
        Check(EditorMessage{}.Empty() && shown(EditorMessage{}).empty(), "No message shows nothing.");
        Check(shown(EditorMessage::Keyed("Editor.errors.divisionRange")) == L"Division must be 1..1024.",
              "A keyed message shows its text.");
        Check(shown(EditorMessage::Keyed("Editor.errors.folderOpenFailed", {EditorMessage::Literal("5")})) ==
                  L"Could not open the document folder (ShellExecute error 5).",
              "An argument fills the message's {}.");
        const auto literal = EditorMessage::Literal("curve.yme:4 [HitSound] \u00e9 {}");
        Check(shown(literal) == L"curve.yme:4 [HitSound] \u00e9 {}" && literal.Describe() == literal.LiteralText(),
              "A literal shows as given, {} included.");
        // The status line's list of sounds that did not analyse nests a keyed reason and the rest of the list.
        const auto rest = EditorMessage::Keyed(
            "Editor.errors.soundFailed",
            {EditorMessage::Literal("Don"), EditorMessage::Literal("bad"), EditorMessage::Literal({})});
        const auto list = EditorMessage::Keyed(
            "Editor.errors.soundFailed",
            {EditorMessage::Literal("Music"), EditorMessage::Keyed("Editor.errors.analysisFailed"), rest});
        Check(shown(list) == L"Music: Audio analysis failed.; Don: bad; ", "A message argument shows translated.");
        Check(shown(EditorMessage::Keyed("Editor.errors.hitSoundNoFile")) == L"An editor hit sound has no file: {}",
              "A {} with no argument stays.");
        Check(EditorMessage::From(std::optional<EditError>{}) == std::nullopt &&
                  EditorMessage::From(EditError{"Chart refusal."}) == EditorMessage::Literal("Chart refusal."),
              "A chart library refusal is text as given.");
        const std::regex named(R"re("(Editor\.errors\.\w+)")re");
        std::set<std::string> keys;
        for (const auto &entry : std::filesystem::recursive_directory_iterator("Client"))
        {
            if (!entry.is_regular_file())
                continue;
            std::ifstream file(entry.path(), std::ios::binary);
            const std::string source{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
            for (std::sregex_iterator found(source.begin(), source.end(), named), end; found != end; ++found)
                keys.insert((*found)[1].str());
        }
        Check(keys.size() > 50, "The editor names its messages by key.");
        for (const auto &key : keys)
            Check(!texts.Get(key).empty(), ("The text table has no " + key).c_str());
    }
    void TestNumberCommit(const EditorActionContext &context)
    {
        const EditorNumberApply seek = [](EditorWorkspace &state, const double milliseconds) {
            return state.Seek(milliseconds);
        };
#ifdef _DEBUG
        threadAllocations = 0;
        const _CRT_ALLOC_HOOK previous = _CrtSetAllocHook(CountAllocation);
        const EditorFieldCommit commit = NumberCommit(seek);
        _CrtSetAllocHook(previous);
        Check(threadAllocations == 0, "Making a number commit allocates nothing.");
#else
        const EditorFieldCommit commit = NumberCommit(seek);
#endif
        Check(commit(context, "12x").has_value(), "Text that is no number is refused.");
        Check(!commit(context, "250") && context.state.TimeMilliseconds() == 250, "A number goes to the workspace.");
        std::cout << "Editor number commit: refusal, value and no allocation passed." << std::endl;
    }

    struct Declared
    {
        EditorForm::Id label, field, button, toggle, choice;
    };
    Declared DeclareAll(EditorForm &form, const UiTheme &theme, int &clicks, bool &on, std::size_t &chosen)
    {
        const ControlTextStyle look{{}, 14, 400, {1, 1, 1, 1}};
        return {form.Label({0, 0, 200, 20}, L"Title", look),
                form.Field({0, 60, 200, 30}, L"BPM", true,
                           [](const EditorActionContext &, const std::string &) -> std::optional<EditorMessage>
                           { return std::nullopt; }),
                form.Button({0, 100, 120, 32}, L"Apply", theme.PrimaryButton(),
                            [&clicks](const EditorActionContext &) { ++clicks; }),
                form.Switch({0, 140, 300, 32}, L"Snap",
                            [&on](const EditorActionContext &, const bool value) { on = value; }),
                form.Choice({0, 180, 300, 28}, {L"A", L"B", L"C"}, theme.CompactTabs(),
                            [&chosen](const EditorActionContext &, const std::size_t index) { chosen = index; })};
    }

    void TestFormControls(const UiTheme &theme, const EditorActionContext &context)
    {
        Visual2DCanvas canvas;
        auto &parent = canvas.Root().CreateChild("Form");
        parent.SetBounds({0, 0, 800, 600});
        EditorForm form{theme, parent};
        int clicks = 0;
        bool on = false;
        std::size_t chosen = 0;
        const Declared ids = DeclareAll(form, theme, clicks, on, chosen);
        Check(form.Count() == 5 && parent.Children().size() == 6,
              "Five controls and the field's caption are six nodes (a switch's caption is its own).");
        const Rect row = form.Node(ids.toggle)->Bounds();
        Check(row.width == 300 && ui_kit::SwitchOf(*form.Node(ids.toggle)).Caption() == L"Snap",
              "A switch covers its whole row with its caption.");
        form.SetText(ids.label, L"Renamed");
        Check(form.Node(ids.label)->GetComponent<TextVisualComponent>()->Text() == L"Renamed", "A label takes new text.");
        form.SetText(ids.toggle, L"Grid");
        form.SetText(ids.button, L"Go");
        Check(ui_kit::SwitchOf(*form.Node(ids.toggle)).Caption() == L"Grid", "A switch takes a new caption.");
        Check(form.Node(ids.button)->GetComponent<TextVisualComponent>()->Text() == L"Go", "A button takes new text.");
        Check(form.Handle(ActionOf(form, ids.button, Action::Clicked{}), context).handled && clicks == 1,
              "A button's click runs its action.");
        Check(form.Handle(ActionOf(form, ids.toggle, Action::ValueCommitted{1}), context).handled && on,
              "A switch's change runs its toggle with the new state.");
        static_cast<void>(form.Handle(ActionOf(form, ids.toggle, Action::ValueCommitted{0}), context));
        Check(!on, "A switch turned off says off.");
        Check(form.Handle(ActionOf(form, ids.choice, Action::SelectionChanged{2}), context).handled && chosen == 2,
              "A choice runs with the chosen index.");
        form.SetOn(ids.toggle, true);
        form.SetChosen(ids.choice, 1);
        Check(ui_kit::SwitchOf(*form.Node(ids.toggle)).IsOn() && ui_kit::TabsOf(*form.Node(ids.choice)).Chosen() == 1,
              "SetOn and SetChosen show the document's state.");
        Check(clicks == 1 && !on && chosen == 2, "Showing the state runs no command.");
        form.SetChosen(ids.button, 0);
        form.SetOn(ids.field, true);
        Check(form.Handle(ActionOf(form, ids.field, Action::Clicked{}), context).handled && clicks == 1,
              "A kind of action a control does not run is still the form's and runs nothing.");
        form.Reset();
        Check(parent.Children().empty(), "Reset removes every control and caption.");
        std::cout << "Editor form controls: label, button, switch, choice passed." << std::endl;
    }

    // Declaring and removing a full form 500 times leaves the Canvas as it was.
    void TestFormStress(const UiTheme &theme)
    {
        constexpr int Rounds = 500;
        Visual2DCanvas canvas;
        auto &parent = canvas.Root().CreateChild("Form");
        parent.SetBounds({0, 0, 800, 600});
        const std::size_t start = parent.Children().size();
        EditorForm form{theme, parent};
        int clicks = 0;
        bool on = false;
        std::size_t chosen = 0;
        const auto began = std::chrono::steady_clock::now();
        for (int round = 0; round < Rounds; ++round)
        {
            static_cast<void>(DeclareAll(form, theme, clicks, on, chosen));
            form.Reset();
            Check(parent.Children().size() == start && form.Count() == 0, "A reset form leaves no node behind.");
        }
        const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
        std::cout << "Editor form stress: " << Rounds << " declare/reset rounds of 5 controls in " << elapsed
                  << " ms, node count back to " << start << "." << std::endl;
    }

    // The shell changes a part's nodes only when that part's own numbers moved; its buttons run when released over
    // them; switching tabs and dragging the timeline many times keep its nodes as they were.
    void TestShell(const UiTheme &theme, EditorUnderTest &editor, TextCatalog &texts, const EditorActionContext &context)
    {
        using Part = EditorShell::Part;
        using Row = EditorTransport::Part;
        using Controls = EditorTransport::Controls;
        Visual2DCanvas canvas{{1280, 720}};
        auto &frame = canvas.CreateNode(Anchor::Center, "Editor");
        EditorShell shell{theme};
        int backs = 0;
        const EditorAction none = [](const EditorActionContext &) {};
        shell.Initialize(canvas, frame, texts, {"Editor.tabs.0", "Editor.tabs.1", "Editor.tabs.2"},
                         {[&backs](const EditorActionContext &) { ++backs; }, none, {none, none, none, none}});
        shell.Resize(1280, 1);
        EditorWorkspace &state = editor.state;
        shell.Refresh(state);
        constexpr auto ShellParts = static_cast<std::size_t>(Part::Count);
        constexpr auto RowParts = static_cast<std::size_t>(Row::Count);
        // The shell's parts, then the transport's.
        const auto counts = [&shell] {
            std::array<std::size_t, ShellParts + RowParts> all{};
            for (std::size_t part = 0; part < ShellParts; ++part)
                all[part] = shell.Redraws(static_cast<Part>(part));
            for (std::size_t part = 0; part < RowParts; ++part)
                all[ShellParts + part] = shell.Transport().Redraws(static_cast<Row>(part));
            return all;
        };
        const auto redrawn = [&](const char *name, const std::vector<Part> &bars, const std::vector<Row> &row,
                                 const auto &change) {
            const auto before = counts();
            change();
            shell.Refresh(state);
            const auto after = counts();
            for (std::size_t part = 0; part < before.size(); ++part)
            {
                const bool wanted = part < ShellParts
                                        ? std::ranges::find(bars, static_cast<Part>(part)) != bars.end()
                                        : std::ranges::find(row, static_cast<Row>(part - ShellParts)) != row.end();
                if (wanted != (after[part] > before[part]))
                    throw std::runtime_error(std::string("Shell: ") + name + " redrew the wrong parts.");
            }
        };
        redrawn("nothing", {}, {}, [] {});
        redrawn("Seek", {}, {Row::Time}, [&] { static_cast<void>(state.Seek(250)); });
        redrawn("SetStatus", {Part::Status}, {}, [&] { state.SetStatus(EditorMessage::Literal("Probe status")); });
        redrawn("SetPlaybackRate", {}, {Row::Controls, Row::Time},
                [&] { static_cast<void>(state.SetPlaybackRate(1.5)); });
        redrawn("ToggleMetronome", {}, {Row::Controls, Row::Time}, [&] {
            state.ToggleMetronome();
            state.ToggleMetronome();
        });
        redrawn("SelectTab", {Part::Menu, Part::Tabs, Part::Captions}, {Row::Views},
                [&] { state.SelectTab(EditorTab::Metadata); });
        redrawn("SetDivision", {}, {}, [&] { static_cast<void>(state.SetDivision(8)); });
        redrawn("ScrollList", {}, {}, [&] { state.ScrollList(1, 5); });
        redrawn("AddNote", {Part::Menu, Part::Captions}, {Row::Time, Row::Range},
                [&] { Check(!state.AddNote({2, {}}, 1), "A note goes in."); });
        Check(shell.Footer().Node(shell.FooterControls().save)->GetComponent<TextVisualComponent>()->Text() ==
                  texts.Get("Editor.saveDirty"),
              "Save marks unsaved changes.");
        // The timeline's thumb follows a range that grows (a note far beyond the end, a slower tempo).
        const auto thumbAt = [&] {
            const auto [begin, end] = state.TimelineRangeMilliseconds();
            const double expected = (state.TimeMilliseconds() - begin) / (end - begin);
            return std::abs(ui_kit::SliderOf(*shell.Transport().Timeline()).Value() - expected) < 1e-4;
        };
        static_cast<void>(state.Seek(1234.5));
        shell.Refresh(state);
        Check(thumbAt(), "The thumb stands at the time's place in the range.");
        Check(shell.Transport().Node(&Controls::time)->GetComponent<TextFieldComponent>()->Text() == L"1235",
              "The paused time field writes whole milliseconds, a half rounded away from zero.");
        const double endBefore = state.TimelineRangeMilliseconds().second;
        Check(!state.AddNote({40, {}}, 1), "A far note goes in.");
        shell.Refresh(state);
        Check(state.TimelineRangeMilliseconds().second > endBefore && thumbAt(), "A longer range moves the thumb.");
        auto slower = state.Document().Pattern();
        slower.baseBpm = 60;
        Check(!state.Replace(slower, state.Document().Effects()), "A slower tempo goes in.");
        shell.Refresh(state);
        Check(thumbAt(), "A slower tempo's range moves the thumb.");
        Check(editor_nodes::NumberText(1'000'000) == L"1000000" && editor_nodes::NumberText(-0.25) == L"-0.25" &&
                  editor_nodes::NumberText(1.0 / 3.0) == L"0.333333",
              "Fixed point without exponent or trailing zeros.");
        using editor_nodes::WholeNumberText;
        Check(WholeNumberText(2'585'410.333333) == L"2585410" && WholeNumberText(1234.5) == L"1235",
              "Whole milliseconds: a fraction rounds to the nearest, a half away from zero.");
        Check(WholeNumberText(12'345'678.9) == L"12345679" && WholeNumberText(1e7) == L"10000000" &&
                  WholeNumberText(1e15) == L"1000000000000000",
              "Large times are whole numbers without an exponent.");
        Check(WholeNumberText(-1234.6) == L"-1235" && WholeNumberText(-0.4) == L"0" && WholeNumberText(-0.0) == L"0",
              "Negative times keep their sign; one that rounds to zero is 0, never -0.");
        // A part left alone keeps even a text written over it until its own number moves.
        auto &status = *shell.StatusLine()->GetComponent<TextVisualComponent>();
        status.SetText(L"Written over");
        static_cast<void>(state.Seek(500));
        shell.Refresh(state);
        Check(status.Text() == L"Written over", "A change of another part leaves the status line alone.");
        state.SetStatus(EditorMessage::Literal("Probe status 2"));
        shell.Refresh(state);
        Check(status.Text() == L"Probe status 2", "The status line shows its own change.");
        // The status line reads between Back and Save.
        const Rect statusBounds = shell.StatusLine()->BoundsInCanvas();
        const Rect backBounds = shell.Footer().Node(shell.FooterControls().back)->BoundsInCanvas();
        const Rect saveBounds = shell.Footer().Node(shell.FooterControls().save)->BoundsInCanvas();
        Check(statusBounds.x >= backBounds.x + backBounds.width && statusBounds.x + statusBounds.width <= saveBounds.x,
              "The status line stands between Back and Save.");

        // While playing the time field shows the running time and takes no typing.
        Visual2DNode *timeField = shell.Transport().Node(&Controls::time);
        if (timeField == nullptr)
            throw std::runtime_error("The transport has its time field.");
        Check(timeField->IsEnabled(), "The time field takes typing while stopped.");
        if (const auto refused = state.TogglePlayback())
            throw std::runtime_error("Playback must start for the time field check: " +
                                     std::string(refused->Describe()));
        shell.Refresh(state);
        const std::wstring running{timeField->GetComponent<TextFieldComponent>()->Text()};
        Check(!timeField->IsEnabled() && running.find(L':') != std::wstring::npos,
              "While playing the time field is off and shows the running time.");
        Check(!state.TogglePlayback(), "Playback stops.");
        shell.Refresh(state);
        Check(timeField->IsEnabled(), "Stopping gives the time field back.");
        // A typed fraction seeks to that exact time; the field then shows it in whole milliseconds.
        auto &typed = *timeField->GetComponent<TextFieldComponent>();
        typed.SetText(L"777.625");
        static_cast<void>(shell.Handle(Action{timeField->Id(), Action::TextSubmitted{}, 0}, context));
        shell.Refresh(state);
        Check(state.TimeMilliseconds() == 777.625 && typed.Text() == L"778",
              "A typed fraction seeks exactly and shows as whole milliseconds.");

        // Back runs when released over it; a press released elsewhere runs nothing.
        Visual2DInputRouter pointer;
        const auto press = [&](const Point at, const bool down, const bool pressed, const bool released) {
            PointerInput input;
            input.available = true;
            input.position = at;
            input.leftButtonDown = down;
            input.leftButtonPressed = pressed;
            input.leftButtonReleased = released;
            pointer.Process(canvas, input);
            canvas.Update(0.0);
            for (const Action &action : canvas.TakeActions())
                static_cast<void>(shell.Handle(action, context));
            shell.Refresh(state);
        };
        const Rect back = shell.Footer().Node(shell.FooterControls().back)->BoundsInCanvas();
        const Point onBack{back.x + back.width * .5F, back.y + back.height * .5F};
        press(onBack, true, true, false);
        Check(backs == 0, "A button does not run on the press.");
        press(onBack, false, false, true);
        Check(backs == 1, "A button runs when released over it.");
        press(onBack, true, true, false);
        press({onBack.x, onBack.y + 300}, true, false, false);
        press({onBack.x, onBack.y + 300}, false, false, true);
        Check(backs == 1, "A press released away from the button runs nothing.");

        // Short stress: two hundred tab switches through the tab bar and a thousand timeline steps.
        const auto nodes = [&canvas] {
            std::size_t count = 0;
            for (std::vector<const Visual2DNode *> stack{&canvas.Root()}; !stack.empty();)
            {
                const Visual2DNode *node = stack.back();
                stack.pop_back();
                ++count;
                for (const auto &child : node->Children())
                    stack.push_back(child.get());
            }
            return count;
        };
        const std::size_t before = nodes();
        auto began = std::chrono::steady_clock::now();
        for (int round = 0; round < 200; ++round)
        {
            // The tab group reports from its own node.
            Visual2DNode *tabs = shell.Tabs();
            if (tabs == nullptr)
                throw std::runtime_error("The tab bar has its tabs.");
            const std::size_t index = round % 2 == 0 ? 2 : 0;
            static_cast<void>(shell.Handle(Action{tabs->Id(), Action::SelectionChanged{index}, 0}, context));
            shell.Refresh(state);
            Check(state.Tab() == static_cast<EditorTab>(index), "A tab chosen in the tab bar is the workspace's tab.");
        }
        const auto tabMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
        Check(nodes() == before, "Switching tabs keeps the shell's nodes.");
        Visual2DNode *timeline = shell.Transport().Timeline();
        const Rect track = timeline->BoundsInCanvas();
        const float y = track.y + track.height * .5F;
        began = std::chrono::steady_clock::now();
        press({track.x + 1, y}, true, true, false);
        double last = state.TimeMilliseconds();
        bool forward = true;
        for (int step = 1; step <= 1000; ++step)
        {
            // The last step goes past the track's end, which holds the timeline at its end.
            const float past = step == 1000 ? 20.0F : 0.0F;
            press({track.x + 1 + (track.width - 2) * static_cast<float>(step) / 1000.0F + past, y}, true, false, false);
            forward = forward && state.TimeMilliseconds() >= last;
            last = state.TimeMilliseconds();
        }
        press({track.x + track.width + 20, y}, false, false, true);
        const auto dragMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
        const auto [begin, end] = state.TimelineRangeMilliseconds();
        Check(forward && std::abs(state.TimeMilliseconds() - end) <= 1, "Dragging the timeline seeks as it goes, to its end.");
        Check(nodes() == before, "Dragging keeps the shell's nodes.");
        std::cout << "Editor shell stress: 200 tab switches " << tabMs << " ms, 1,000 timeline steps " << dragMs << " ms."
                  << std::endl;
        shell.Shutdown();
        Check(canvas.Overlays().OpenCount() == 0, "Shutdown leaves no menu open.");

        // A skin change while the editor lives: the shell takes the theme's new looks at its next Refresh.
        const auto skinnedOwner = std::make_unique<UiTheme>(theme.Fonts());
        UiTheme &skinned = *skinnedOwner;
        Visual2DCanvas skinCanvas{{1280, 720}};
        auto &skinFrame = skinCanvas.CreateNode(Anchor::Center, "Editor");
        EditorShell themed{skinned};
        themed.Initialize(skinCanvas, skinFrame, texts, {"Editor.tabs.0", "Editor.tabs.1", "Editor.tabs.2"},
                          {none, none, {none, none, none, none}});
        themed.Resize(1280, 1);
        themed.Refresh(state);
        const auto backLook = [&themed] {
            return themed.Footer().Node(themed.FooterControls().back)->GetComponent<ButtonStyleComponent>()->Style();
        };
        Check(!backLook().frame.states.normalImage, "Without a skin Back is a box.");
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection selection{assets};
        selection.Initialize(L"Default Skin");
        SizedRenderer renderer;
        ScreenVisual2DManager pictures;
        pictures.Initialize(renderer, {1280, 720});
        skinned.Refresh(selection, pictures);
        themed.Refresh(state);
        Check(static_cast<bool>(backLook().frame.states.normalImage) && backLook().frame.slices.right > 0,
              "After the skin change Back takes the skin's slanted shape.");
        themed.Shutdown();
        // The theme was made before pictures, so it would outlive it: its images end here, while pictures lives.
        skinned.ReleaseImages();
        Check(pictures.LiveLeases() == 0, "Releasing the theme's images ends every lease it held.");
        std::cout << "Editor shell: own numbers only, release to run, tabs and timeline passed." << std::endl;
    }

    // The bars divide the frame at every aspect ratio: the menu bar with the tabs on top, the body between, the
    // transport row and the footer at the bottom. Nothing in the rows overlaps or leaves them, in any language and at
    // either end of the rate; the views' place does not change with the tab.
    void TestShellLayout(const UiTheme &theme, EditorUnderTest &editor, TextCatalog &texts)
    {
        namespace layout = editor_layout;
        using Controls = EditorTransport::Controls;
        static_assert(layout::BodyTop == 36 && layout::BodyBottom == 644 && layout::BodyHeight == 608);
        static_assert(layout::BodyBottom + layout::TransportHeight + layout::FooterHeight == layout::Height);
        Visual2DCanvas canvas{{1280, 720}};
        auto &frame = canvas.CreateNode(Anchor::Center, "Editor");
        EditorShell shell{theme};
        const EditorAction none = [](const EditorActionContext &) {};
        shell.Initialize(canvas, frame, texts, {"Editor.tabs.0", "Editor.tabs.1", "Editor.tabs.2"},
                         {none, none, {none, none, none, none}});
        EditorWorkspace &state = editor.state;
        const auto named = [&frame](const std::string_view name) -> Rect {
            for (const auto &child : frame.Children())
            {
                if (child->Name() == name)
                    return child->BoundsInCanvas();
            }
            throw std::runtime_error("The shell has its bars.");
        };
        const auto same = [](const float a, const float b) { return std::abs(a - b) < .01F; };
        // rects in order from left to right, each inside bar and after the one before it.
        const auto inOrder = [](const Rect bar, const std::vector<Rect> &rects) {
            float right = bar.x;
            for (const Rect &rect : rects)
            {
                const bool inside = rect.y >= bar.y - .01F && rect.y + rect.height <= bar.y + bar.height + .01F;
                if (!inside || rect.x < right - .01F)
                    return false;
                right = rect.x + rect.width;
            }
            return right <= bar.x + bar.width + .01F;
        };
        const auto before = texts.CurrentLanguage();
        for (const Language language : {Language::English, Language::Korean, Language::Japanese})
        {
            texts.SetLanguage(language);
            // 16:9, 21:9, 32:9, and 4:3, which scales the 16:9 frame between letterbox bands.
            for (const float width : {1280.0F, 1680.0F, 2560.0F, 960.0F})
            {
                const auto fitted = layout::CalculateFrame(width);
                frame.Transform().SetScale(fitted.scale, fitted.scale, 1);
                shell.Resize(fitted.width, fitted.scale);
                state.SelectTab(EditorTab::Compose);
                shell.Refresh(state);
                canvas.Update(0.0);
                const float halfHeight = layout::Height * .5F * fitted.scale;
                const float halfWidth = fitted.width * .5F * fitted.scale, menuHeight = layout::MenuHeight * fitted.scale;
                const Rect menu = named("Editor.MenuBar"), row = named("Editor.Transport");
                const Rect footer = named("Editor.Footer");
                const bool top = same(menu.y + menu.height, halfHeight) && same(menu.height, menuHeight);
                const bool bottom = same(footer.y, -halfHeight) && same(row.y, footer.y + footer.height);
                Check(top && bottom, "The menu bar is at the top, the transport stands on the footer.");
                Check(same(row.y + row.height, halfHeight - layout::BodyBottom * fitted.scale),
                      "The body ends where the transport starts.");
                for (const Rect &bar : {menu, row, footer})
                    Check(same(bar.x, -halfWidth) && same(bar.width, halfWidth * 2), "A bar is as wide as the frame.");
                std::vector<Rect> controls;
                for (const auto control : {&Controls::views, &Controls::play, &Controls::first, &Controls::last,
                                           &Controls::time, &Controls::slower, &Controls::rate, &Controls::faster,
                                           &Controls::metronome})
                    controls.push_back(shell.Transport().Node(control)->BoundsInCanvas());
                controls.push_back(shell.Transport().Timeline()->BoundsInCanvas());
                Check(inOrder(row, controls), "The transport's controls stand side by side inside the row.");
                Check(controls.back().width >= 400 * fitted.scale, "The timeline keeps most of the row.");
                const Rect views = controls.front(), tabs = shell.Tabs()->BoundsInCanvas();
                Check(inOrder(menu, {tabs}), "The tabs are on the menu bar.");
                state.SelectTab(EditorTab::Audio);
                shell.Refresh(state);
                const Rect moved = shell.Transport().Node(&Controls::views)->BoundsInCanvas();
                Check(same(moved.x, views.x) && same(moved.width, views.width), "The view tabs keep their place.");
            }
        }
        texts.SetLanguage(before);
        frame.Transform().SetScale(1, 1, 1);
        shell.Shutdown();
        std::cout << "Editor shell layout: bars and controls at 16:9, 21:9, 32:9 and 4:3 in 3 languages passed."
                  << std::endl;
    }

    // Compose's places at every divider height, from 16:9 to 32:9, in both views: every place has a size, none overlaps
    // another or leaves the body, the sides and the lane keep their size, and a wider screen widens only the middle.
    void TestComposePlaces()
    {
        namespace layout = editor_layout;
        const Rect body{0, layout::BodyTop, 0, layout::BodyHeight};
        const auto apart = [](const Rect &a, const Rect &b) {
            const bool beside = a.x + a.width <= b.x + .01F || b.x + b.width <= a.x + .01F;
            return beside || a.y + a.height <= b.y + .01F || b.y + b.height <= a.y + .01F;
        };
        const auto fits = [&](const std::vector<Rect> &rects, const float width) {
            for (std::size_t i = 0; i < rects.size(); ++i)
            {
                const Rect &rect = rects[i];
                const bool sized = rect.width > 0 && rect.height > 0;
                const bool across = rect.x >= 0 && rect.x + rect.width <= width + .01F;
                const bool down = rect.y >= body.y && rect.y + rect.height <= body.y + body.height + .01F;
                Check(sized && across && down, "A Compose place lies in the body.");
                for (std::size_t j = i + 1; j < rects.size(); ++j)
                    Check(apart(rect, rects[j]), "Compose places do not overlap.");
            }
        };
        static_assert(layout::EffectLineCount == 10, "Ten head lines: Speed and Zones take a line per kind.");
        std::size_t checked = 0;
        constexpr std::array rowsReversed{EditorEffectRow::Zones,        EditorEffectRow::HitSounds,
                                          EditorEffectRow::AudioEffects, EditorEffectRow::Volume,
                                          EditorEffectRow::Speed,        EditorEffectRow::Timing};
        // 16:9, 21:9 and 32:9 screens widen the frame; a 4:3 one (960 logical) scales the 16:9 frame.
        for (const float width : {layout::CalculateFrame(960).width, 1280.0F, 1680.0F, 2560.0F})
        {
            for (int split = MinEditorSplitHeight; split <= MaxEditorSplitHeight; ++split)
            {
                if (FitEditorSplitHeight(split) != split)
                    continue;
                const auto at = layout::RealtimePlaces(width, static_cast<float>(split));
                fits({at.tools, at.centre, at.inspector, at.heads, at.ruler, at.strip, at.graph, at.list}, width);
                // The divider's press area spans its line, over the panels and the ruler; its grip is in the middle.
                const float line = at.tools.y + at.tools.height;
                const bool centred = at.split.y + at.split.height * .5F == line && at.ruler.y == line;
                Check(centred && at.split.width == width && at.split.height == layout::SplitHit * 2,
                      "The divider's press area lies across its line.");
                const bool gripInside = at.splitGrip.y >= at.split.y &&
                                        at.splitGrip.y + at.splitGrip.height <= at.split.y + at.split.height;
                Check(gripInside && std::abs(at.splitGrip.x + at.splitGrip.width * .5F - width * .5F) < .01F,
                      "The divider's grip is in its middle.");
                const bool sides = at.tools.width == 288 && at.inspector.width == 288 && at.list.width == 288;
                Check(sides && at.strip.y == at.ruler.y + layout::RulerHeight, "The strip follows the ruler.");
                const bool inside =
                    at.preview.x >= at.centre.x && at.preview.x + at.preview.width <= at.centre.x + at.centre.width;
                Check(inside && std::abs(at.preview.width * 9 / 16 - at.preview.height) < .5F,
                      "Preview is a 16:9 picture inside the centre.");
                // The Taiko lane across the centre: its band, its captions over it and a big note all fit, the
                // judgement line stands in it, and the whole centre is the edit area.
                const auto lane = taiko_editor_layout::RealtimeLaneIn(at.centre);
                const float big = taiko_editor_layout::RealtimeNoteDiameter * 1.5F;
                const float captions = lane.band.y - taiko_editor_layout::RealtimeCaptionHeight * 2;
                Check(captions >= at.centre.y && lane.band.y + lane.band.height <= at.centre.y + at.centre.height &&
                          big <= lane.band.height,
                      "The lane's band, its captions and a big note fit in the centre.");
                Check(lane.judgeX > at.centre.x && lane.judgeX < at.centre.x + at.centre.width &&
                          std::abs(lane.centerY - (lane.band.y + lane.band.height * .5F)) < .01F,
                      "The judgement line stands in the centre, on the band's middle.");
                // Ten head lines (Speed and Zones a line per kind) fit beside the strip and the graph, in any order.
                for (const EditorRowOrder &order : {EditorRowOrder{}, EditorRowOrder(rowsReversed)})
                {
                    const Rect last = at.EffectHead(order, layout::EffectRows.size() - 1);
                    Check(last.y + last.height <= at.graph.y + at.graph.height + .01F, "Every effect row's head fits.");
                }
                Check(at.HeadLineHeight() >= layout::MinimumHeadLine, "No head line is lower than the minimum.");
                Check(layout::VisibleListRows(at.list.height) >= 3, "The list shows three rows at least.");
                ++checked;
            }
            const auto score = layout::ScorePlaces(width);
            fits({score.tools, score.inspector, score.score}, width);
        }
        Check(layout::VisibleListRows(layout::RealtimePlaces(1280, DefaultEditorSplitHeight).list.height) == 9,
              "Nine rows at the default divider.");
        for (const auto &[split, effects] : {std::pair{240.0F, 348.0F}, {360.0F, 228.0F}, {396.0F, 192.0F}})
        {
            const auto at = layout::RealtimePlaces(1280, split);
            Check(std::abs(at.graph.y + at.graph.height - at.strip.y - effects) < .01F,
                  "The effect area (strip and graph) takes the height under the ruler.");
        }
        // A drag moves the divider in 8-pixel steps (half a step rounds on), within 240..396.
        constexpr std::array<std::tuple<int, float, int>, 10> drags{{{360, 0.0F, 360},
                                                                      {360, 3.0F, 360},
                                                                      {360, 4.0F, 368},
                                                                      {360, -4.0F, 360},
                                                                      {360, -5.0F, 352},
                                                                      {360, -1000.0F, MinEditorSplitHeight},
                                                                      {360, 1000.0F, MaxEditorSplitHeight},
                                                                      {392, 4.0F, MaxEditorSplitHeight},
                                                                      {240, -3.0F, MinEditorSplitHeight},
                                                                      {240, 156.0F, MaxEditorSplitHeight}}};
        for (const auto &[pressed, travel, expected] : drags)
            Check(layout::DraggedSplitHeight(pressed, travel) == expected, "A drag moves the divider by steps.");
        // Stress: 1000 drags between the ends, each giving a height whose places all fit.
        for (int round = 0; round < 1000; ++round)
        {
            const int height = layout::DraggedSplitHeight(round % 2 == 0 ? MinEditorSplitHeight : MaxEditorSplitHeight,
                                                          round % 2 == 0 ? 1000.0F : -1000.0F);
            const auto at = layout::RealtimePlaces(1280, static_cast<float>(height));
            Check(at.graph.height > 0 && at.list.height > 0, "Every end of a drag leaves the effects room.");
        }
        std::cout << "Compose places: " << checked << " divider heights and widths passed." << std::endl;
    }

    // The effect rows' heads show what applies at the current time (EDIT-01.24): with every kind changing at measure 2,
    // each head line reads the value before it at 1000 ms and the new one at 2100 ms, and the Zones' squares turn with
    // them. The rules between the six rows (EDIT-01.23) stand at
    // the rows' tops but the first, over the heads, and follow a row moved to another place.
    void TestHeadsFollowTime(EditorUnderTest &editor, const UiTheme &theme, const TextCatalog &texts)
    {
        using namespace std::chrono_literals;
        auto &state = editor.state;
        auto &view = editor.view;
        state.SelectTab(EditorTab::Compose);
        state.ShowView(ComposeView::Realtime);
        state.ClosePanel();
        auto pattern = EditorUnderTest::Pattern();
        pattern.timing.push_back({{1, {}}, TimingDirectiveType::Bpm, 180});
        EffectDocument effects;
        const auto change = [&](const EffectCommandType type, const double value, const std::string_view bus = {}) {
            EffectCommand command;
            command.position = {1, {}};
            command.kind = MakeEffectKind(type);
            if (!bus.empty())
                SetEffectBus(command.kind, bus);
            command.beginValue = command.endValue = value;
            effects.commands.push_back(command);
        };
        change(EffectCommandType::ScrollSpeed, 1.5);
        change(EffectCommandType::NoteSpeed, .8);
        change(EffectCommandType::BusVolume, .5, "HitSound");
        change(EffectCommandType::ReverbSend, .3);
        change(EffectCommandType::SyncopationZone, 1);
        change(EffectCommandType::Highlight, 1);
        change(EffectCommandType::MeasureLineVisible, 0);
        const auto choices = state.Mode().SoundChoices(texts);
        Check(!choices.empty(), "The mode names its hit sounds.");
        effects.hitSounds.emplace("2", "don2.wav");
        effects.hitSoundChanges.push_back({{1, {}}, "2", choices.front().keyType, {}});
        if (const auto refused = state.Replace(pattern, effects))
            throw std::runtime_error("The fixture takes the changes: " + std::string(refused->Describe()));
        const auto *heads = FindNamedNode(view.Canvas().Root(), "Compose.Heads");
        if (heads == nullptr)
            throw std::runtime_error("The heads are missing.");
        // The texts of the heads' shown labels, and how many of their boxes show.
        const auto shown = [&] {
            std::vector<std::wstring> texts;
            std::size_t boxes = 0;
            for (std::vector<const Visual2DNode *> stack{heads}; !stack.empty();)
            {
                const Visual2DNode *node = stack.back();
                stack.pop_back();
                if (!node->IsVisible())
                    continue;
                if (const auto *label = node->Name() == "Label" ? node->GetComponent<TextVisualComponent>() : nullptr)
                    texts.emplace_back(label->Text());
                boxes += node->Name() == "Box" ? 1 : 0;
                for (const auto &child : node->Children())
                    stack.push_back(child.get());
            }
            return std::pair{texts, boxes};
        };
        const auto has = [](const std::vector<std::wstring> &texts, const std::wstring_view part) {
            return std::ranges::any_of(texts, [part](const std::wstring &text) { return text.find(part) != std::wstring::npos; });
        };
        const auto at = [&](const double milliseconds) {
            Check(!state.Seek(milliseconds), "The cursor moves.");
            view.Build();
            return shown();
        };
        const auto hasAll = [&has](const std::vector<std::wstring> &texts,
                                   const std::initializer_list<std::wstring_view> parts) {
            return std::ranges::all_of(parts, [&](const std::wstring_view part) { return has(texts, part); });
        };
        const auto [before, boxesBefore] = at(1000);
        Check(hasAll(before, {L"120 ·", L"100%", display_text::NoValue, L"Def · Def"}) && !has(before, L"1.50"),
              "Before the change the heads read the values playing there.");
        const auto [after, boxesAfter] = at(2100);
        Check(hasAll(after, {L"180 ·", L"1.50", L"0.80", L"50%"}),
              "After it Timing, Scroll, Note and Volume read the new values.");
        Check(hasAll(after, {L"Rev 0.30", L"2 · Def"}) && !has(after, L"Def · Def"),
              "Audio FX and Hit sounds read the new ones.");
        Check(boxesAfter == boxesBefore + 1, "Syncopation and Highlight light their squares, Bar lines puts its out.");
        // Playing moves the time through the same change (EditorWorkspace::UpdatePlayback raises EditorChange::Time at
        // each presented step), which the heads follow as they follow these seeks; this fixture has no music, so its
        // playback never starts the clock and is not stepped here.
        // The rules between the rows: five, at each row's top but the first's, across the heads; a moved row takes
        // them along.
        const auto rules = [&] {
            std::vector<float> ys;
            const Rect &head = view.Places().heads;
            for (const auto &child : heads->Children())
            {
                const Rect bounds = child->BoundsInCanvas();
                const bool across = child->Name() == "Box" && std::abs(bounds.width - head.width) < .01F;
                if (across && std::abs(bounds.height - theme.Compose().rowRuleWidth) < .01F)
                    ys.push_back(360 - (bounds.y + bounds.height * .5F));
            }
            std::ranges::sort(ys);
            return ys;
        };
        const auto expected = [&] {
            std::vector<float> ys;
            for (std::size_t index = 1; index < editor_layout::EffectRows.size(); ++index)
                ys.push_back(view.Places().EffectHead(state.RowOrder(), index).y);
            return ys;
        };
        const auto matches = [&] {
            const auto found = rules(), wanted = expected();
            return found.size() == wanted.size() &&
                   std::ranges::equal(found, wanted, [](const float a, const float b) { return std::abs(a - b) < .01F; });
        };
        Check(matches(), "Five rules stand between the six rows.");
        Check(state.MoveRow(EditorPanel::ScrollSpeed, editor_layout::EffectRows.size() - 1), "Speed moves to the bottom.");
        view.Build();
        Check(matches(), "The rules follow the moved row.");
        Check(state.MoveRow(EditorPanel::ScrollSpeed, 1), "Speed goes back.");
        state.Undo();
        view.Build();
        std::cout << "Effect heads: values before and after a change, rules between the rows passed."
                  << std::endl;
    }

    // Preview's switch (the view's PreviewLive, which the Scene saves in Option.ini): off, edits compile nothing however
    // many frames pass; on again, one compile. The Compose tab's Preview view follows it every frame (Advance).
    void TestPreviewSwitch(EditorUnderTest &editor)
    {
        using namespace std::chrono_literals;
        auto &state = editor.state;
        auto &view = editor.view;
        state.SelectTab(EditorTab::Compose);
        state.ShowView(ComposeView::Preview);
        view.Build();
        const auto &compose = static_cast<const EditorComposeTab &>(view.TabOf(EditorTab::Compose));
        const auto &play = compose.Preview().Play();
        const auto frames = [&](const int count) {
            for (int frame = 0; frame < count; ++frame)
            {
                view.Advance(1.0 / 60);
                std::this_thread::sleep_for(1ms);
            }
        };
        const auto settle = [&] {
            // Long enough for QuietTime and the worker; the frames take the finished play.
            frames(static_cast<int>(EditorPreviewPlay::QuietTime / 1ms) + 20);
            for (int frame = 0; frame < 2000 && play.Compiling(); ++frame)
                frames(1);
        };
        settle();
        Check(view.PreviewLive() && play.Live() && play.Session() != nullptr, "Preview starts live with a play.");
        const std::size_t compiles = play.Compiles(), notes = play.Session()->PlayableNoteCount();
        view.SetPreviewLive(false);
        frames(1);
        Check(!play.Live(), "The switch reaches Preview at the next frame.");
        for (int edit = 0; edit < 3; ++edit)
        {
            Check(!state.AddNote({40, Rational{edit, 4}}, 1), "The fixture takes the note.");
            settle();
        }
        Check(play.Compiles() == compiles, "With the switch off, edits compile nothing.");
        view.SetPreviewLive(true);
        frames(1);
        Check(play.Live() && play.Compiles() == compiles + 1, "Turning it on compiles once at once.");
        settle();
        Check(play.Compiles() == compiles + 1 && play.Session() != nullptr && play.Session()->PlayableNoteCount() == notes + 3,
              "One compile shows every edit made while it was off.");
        state.SelectTab(EditorTab::Metadata);
        view.Build();
        std::cout << "Preview switch: off compiles nothing, on compiles once passed." << std::endl;
    }

    // Preview's pane shows the play screen's 1280x720 scaled into the picture and cuts off what lies outside it, so
    // nodes placed as on the play screen stand where they should.
    void TestPreviewPane(ScreenVisual2DManager &visuals, const TextCatalog &texts)
    {
        Visual2DCanvas canvas{{1280, 720}};
        auto &parent = canvas.CreateNode(Anchor::Center, "Editor");
        const BuiltInAssets assets = InstallTestAssets();
        const SkinSetSelection skin{assets};
        const UiFonts fonts{assets};
        ChartLoadWorkers workers;
        EditorPreviewPane pane{skin, fonts, workers};
        pane.Initialize(visuals, texts, canvas, parent, 1);
        const auto places = editor_layout::RealtimePlaces(1280, DefaultEditorSplitHeight);
        const auto toNode = [](const Rect &r) { return Rect{r.x - 640, 360 - r.y - r.height, r.width, r.height}; };
        pane.Place(toNode(places.centre), toNode(places.preview), 1.5F);
        // A panel over the whole play screen covers the picture; one half outside it is clipped there.
        auto &full = CreatePanel(pane.Screen(), {-640, -360, 1280, 720}, "Full");
        auto &corner = CreatePanel(pane.Screen(), {600, 320, 160, 160}, "Corner");
        canvas.Update(0.0);
        const Rect picture = toNode(places.preview), covered = full.BoundsInCanvas(), outside = corner.BoundsInCanvas();
        const auto same = [](const float a, const float b) { return std::abs(a - b) < .01F; };
        Check(same(covered.x, picture.x) && same(covered.y, picture.y), "The play screen fills the picture.");
        Check(same(covered.width, picture.width) && same(covered.height, picture.height),
              "The play screen fills the picture.");
        Check(outside.x + outside.width > picture.x + picture.width, "The fixture reaches past the picture.");
        const Visual2DNode *clip = pane.Screen().Parent();
        Check(clip != nullptr && clip->ClipRect().has_value(), "The picture cuts off what lies outside it.");
        Check(clip == nullptr || same(clip->ClipRect()->width, picture.width), "The cut is the picture's own size.");
        Check(same(pane.PixelScale(), 1.5F * picture.height / 720), "A play screen pixel is as small as it is drawn.");
        pane.Shutdown();
        std::cout << "Preview pane: the play screen scaled and clipped into its picture passed." << std::endl;
    }

    // The transport's own controls: the view tabs are Compose's and off elsewhere; the jumps go where Z and X go, from
    // any tab; the metronome's switch and the workspace agree; Create locks the tabs and with them the views. Short
    // stress: 1,000 view changes and metronome toggles keep the row's nodes.
    void TestTransport(const UiTheme &theme, EditorUnderTest &editor, TextCatalog &texts,
                       const EditorActionContext &context)
    {
        using Controls = EditorTransport::Controls;
        Visual2DCanvas canvas{{1280, 720}};
        auto &frame = canvas.CreateNode(Anchor::Center, "Editor");
        EditorTransport row{theme};
        const EditorAction none = [](const EditorActionContext &) {};
        row.Initialize(frame, texts, {none, none, none, none});
        row.Resize(1280);
        EditorWorkspace &state = editor.state;
        Visual2DInputRouter pointer;
        const auto feed = [&](const Point at, const bool down, const bool released) {
            PointerInput input;
            input.available = true;
            input.position = at;
            input.leftButtonDown = input.leftButtonPressed = down;
            input.leftButtonReleased = released;
            pointer.Process(canvas, input);
            canvas.Update(0.0);
            for (const Action &action : canvas.TakeActions())
                static_cast<void>(row.Handle(action, context));
            row.Refresh(state);
        };
        const auto press = [&](const Visual2DNode &node) {
            const Rect bounds = node.BoundsInCanvas();
            const Point at{bounds.x + bounds.width * .5F, bounds.y + bounds.height * .5F};
            feed(at, true, false);
            feed(at, false, true);
        };
        const auto views = [&row]() -> TabGroupComponent & { return ui_kit::TabsOf(*row.Node(&Controls::views)); };
        const auto pressView = [&](const ComposeView view) { press(*views().TabNode(static_cast<std::size_t>(view))); };
        const auto enabled = [&views] {
            return std::ranges::all_of(views().Tabs(), [](const Tab &tab) { return tab.enabled; });
        };

        state.SelectTab(EditorTab::Compose);
        state.ShowView(ComposeView::Realtime);
        row.Refresh(state);
        canvas.Update(0.0);
        Check(enabled() && views().Chosen() == std::size_t{0}, "Compose opens on Realtime with the views on.");
        pressView(ComposeView::Score);
        Check(state.Score().View() == ComposeView::Score && views().Chosen() == std::size_t{1}, "Score is the view.");
        pressView(ComposeView::Preview);
        Check(state.Score().View() == ComposeView::Preview && views().Chosen() == std::size_t{2},
              "Preview is the third view.");
        pressView(ComposeView::Score);
        for (const EditorTab tab : {EditorTab::Audio, EditorTab::Metadata})
        {
            state.SelectTab(tab);
            row.Refresh(state);
            canvas.Update(0.0);
            Check(!enabled() && views().Chosen() == std::size_t{1}, "Another tab turns the views off and keeps it.");
            pressView(ComposeView::Realtime);
            Check(state.Tab() == tab && state.Score().View() == ComposeView::Score, "An off view takes no press.");
        }

        // The jumps from the Metadata tab: the first note, then 0 ms, then the first note again, as Z does.
        Check(!state.Document().Notes().empty(), "The fixture has notes.");
        Check(!state.SeekFirstNote(), "Z goes to the first note.");
        const double first = state.TimeMilliseconds();
        Check(!state.Seek(first + 500), "The cursor leaves the first note.");
        press(*row.Node(&Controls::first));
        Check(state.TimeMilliseconds() == first, "The first jump goes to the first note.");
        press(*row.Node(&Controls::first));
        Check(state.TimeMilliseconds() == 0, "Pressed again it goes to 0 ms.");
        press(*row.Node(&Controls::last));
        const double last = state.TimeMilliseconds();
        Check(!state.Seek(0) && !state.SeekLastNote() && state.TimeMilliseconds() == last, "The last jump is X.");

        // The metronome: a press turns it, and a change from elsewhere (the Audio tab's switch) shows here.
        const auto on = [&row] { return ui_kit::SwitchOf(*row.Node(&Controls::metronome)).IsOn(); };
        if (state.Metronome().Enabled())
            state.ToggleMetronome();
        row.Refresh(state);
        Check(!on(), "The switch shows the metronome off.");
        press(*row.Node(&Controls::metronome));
        Check(on() && state.Metronome().Enabled(), "A press turns it on.");
        state.ToggleMetronome();
        row.Refresh(state);
        Check(!on(), "Turned off elsewhere, the switch shows it.");

        state.SelectTab(EditorTab::Compose);
        row.Refresh(state);
        canvas.Update(0.0);
        const auto nodes = [&frame] {
            std::size_t count = 0;
            for (std::vector<const Visual2DNode *> stack{&frame}; !stack.empty();)
            {
                const Visual2DNode *node = stack.back();
                stack.pop_back();
                ++count;
                for (const auto &child : node->Children())
                    stack.push_back(child.get());
            }
            return count;
        };
        const std::size_t before = nodes();
        const auto began = std::chrono::steady_clock::now();
        for (int round = 0; round < 1000; ++round)
        {
            const auto view = static_cast<ComposeView>(round % static_cast<int>(ComposeViewCount));
            pressView(view);
            press(*row.Node(&Controls::metronome));
            Check(state.Score().View() == view && on() == (round % 2 == 0), "Each press changes its own.");
        }
        const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
        Check(nodes() == before, "View changes and toggles make no nodes.");
        state.ShowView(ComposeView::Realtime);
        row.Shutdown();
        Check(nodes() == 1, "Shutdown removes the row.");
        std::cout << "Editor transport: views, jumps, metronome passed; 1,000 view changes and toggles " << elapsed
                  << " ms." << std::endl;
    }

    // The Taiko Metadata form: the mode lists its fields and buttons and the editor makes them. Values show the
    // document; a commit edits it; Chart by is one line whatever the makers (EditorListTests edits them).
    void TestMetadataForm(const UiTheme &theme, EditorUnderTest &editor, TextCatalog &texts,
                          const EditorActionContext &context)
    {
        Visual2DCanvas canvas{{1280, 720}};
        auto &frame = canvas.CreateNode(Anchor::Center, "Editor");
        auto &node = frame.CreateChild("Editor.Metadata");
        node.SetBounds({-640, -360, 1280, 720});
        EditorForm form{theme, node};
        EditorModeForm modeForm{form, theme, editor.view};
        EditorWorkspace &state = editor.state;
        auto &mode = state.Mode();
        const auto show = [&] { mode.ShowMetadata(modeForm, state, texts); };
        // The fields in the order the mode declared them, and the buttons by caption.
        const auto fields = [&node] {
            std::vector<Visual2DNode *> found;
            for (const auto &child : node.Children())
            {
                if (child->Name() == "Field.Box")
                    found.push_back(child->Children().back().get());
            }
            return found;
        };
        const auto button = [&node](const std::wstring_view caption) -> Visual2DNode * {
            Visual2DNode *found = nullptr;
            for (const auto &child : node.Children())
            {
                const auto *label = child->Name() == "Button" ? child->GetComponent<TextVisualComponent>() : nullptr;
                found = label != nullptr && label->Text() == caption ? child.get() : found;
            }
            return found;
        };
        const auto valueOf = [](Visual2DNode *field) {
            return std::wstring(field->GetComponent<TextFieldComponent>()->Text());
        };
        const auto commit = [&](Visual2DNode *field, const std::wstring &typed) {
            field->GetComponent<TextFieldComponent>()->SetText(typed);
            const auto answer = form.Handle(Action{field->Id(), Action::TextSubmitted{}, 0}, context);
            Check(answer.handled && !answer.refused, "A metadata field commits.");
            show();
        };
        // The label of node that reads text.
        const auto reads = [&node](const std::wstring_view text) {
            return std::ranges::any_of(node.Children(), [text](const auto &child) {
                const auto *label = child->Name() == "Label" ? child->template GetComponent<TextVisualComponent>() : nullptr;
                return label != nullptr && label->Text() == text;
            });
        };
        // Name, romanized name, tags, JudgeLevel, HP, Base BPM, Offset, BG, x, y.
        constexpr std::size_t NameField = 0, RomanizedNameField = 1, BaseBpmField = 5;
        show();
        auto all = fields();
        Check(all.size() == 10, "The pattern and the BG make ten fields.");
        const std::wstring bpm = editor_nodes::NumberText(state.Document().Pattern().baseBpm);
        Check(valueOf(all[BaseBpmField]) == bpm, "The Base BPM field shows the document's value.");
        // Where the document keeps its first note: the name field takes the header alone (ReplaceHeader) and keeps it,
        // the Base BPM field builds the chart again.
        const auto firstNote = [&state] {
            std::vector<const CompiledPatternNote *> notes;
            state.Document().NotesInTimeRange(RhythmTime::min(), RhythmTime::max(), notes);
            return notes.empty() ? nullptr : notes.front();
        };
        const auto *beforeName = firstNote();
        Check(beforeName != nullptr, "The form's chart has notes.");
        commit(all[NameField], L"Song A");
        Check(state.Document().Pattern().name == "Song A", "A committed name goes into the pattern.");
        Check(firstNote() == beforeName, "The name field changes the header alone.");
        state.Undo();
        Check(firstNote() == beforeName && state.Document().Pattern().name != "Song A",
              "Undo of the name changes the header alone.");
        state.Redo();
        Check(firstNote() == beforeName && state.Document().Pattern().name == "Song A",
              "Redo of the name changes the header alone.");
        show();
        commit(fields()[RomanizedNameField], L"Song R");
        const Rect namePlace = fields()[NameField]->Parent()->BoundsInCanvas();
        const Rect romanizedPlace = fields()[RomanizedNameField]->Parent()->BoundsInCanvas();
        Check(state.Document().Pattern().romanizedName == "Song R" && romanizedPlace.x == namePlace.x &&
                  romanizedPlace.y + romanizedPlace.height < namePlace.y,
              "The romanized name stands right below the name.");
        // Chart by shows every maker on one line, cut where it does not fit; the rows below keep their place.
        Check(reads(L"—") && button(texts.Get("Editor.editList")) != nullptr, "A chart without makers says so.");
        const Rect bpmPlace = fields()[BaseBpmField]->Parent()->Bounds();
        const auto setMakers = [&](const std::vector<std::string> &names) {
            auto pattern = state.Document().Pattern();
            pattern.makers.clear();
            for (const auto &name : names)
                pattern.makers.push_back({name, {}});
            Check(!state.Replace(std::move(pattern), state.Document().Effects()), "The makers go in.");
            show();
        };
        setMakers({"Alice", "Bob"});
        Check(reads(L"Alice, Bob"), "Chart by names the makers in their order.");
        setMakers(std::vector<std::string>(40, "A maker"));
        Check(std::ranges::any_of(node.Children(), [](const auto &child) {
                  const auto *label = child->Name() == "Label" ? child->template GetComponent<TextVisualComponent>() : nullptr;
                  return label != nullptr && label->Text().starts_with(L"A maker, A maker") && label->Text().ends_with(L"…");
              }),
              "Makers past the line end in an ellipsis.");
        const Rect bpmAfter = fields()[BaseBpmField]->Parent()->Bounds();
        Check(bpmAfter.x == bpmPlace.x && bpmAfter.y == bpmPlace.y, "Forty makers leave the Base BPM where it was.");
        setMakers({"Alice"});
        // The hit sound table's button stands under the rows, and under the — of an empty table, which takes a row too.
        const auto tableTop = [&] { return button(texts.Get("Editor.hitSoundTable"))->Bounds().y; };
        const auto setSounds = [&](const std::map<std::string, std::filesystem::path> &sounds) {
            auto effects = state.Document().Effects();
            effects.hitSounds.clear();
            effects.hitSounds.insert(sounds.begin(), sounds.end());
            Check(!state.Replace(state.Document().Pattern(), std::move(effects)), "The hit sounds go in.");
            show();
        };
        const float empty = tableTop();
        setSounds({{"1", "a.wav"}});
        const float one = tableTop();
        setSounds({{"1", "a.wav"}, {"2", "b.wav"}});
        Check(empty == one && tableTop() < one, "An empty hit sound table keeps the room of one row over its button.");
        setSounds({});
        const auto revision = state.Document().Revision();
        // 60.000 is the Base BPM already there: the text changed, the value did not.
        commit(fields()[BaseBpmField], editor_nodes::NumberText(state.Document().Pattern().baseBpm) + L".000");
        Check(state.Document().Revision() == revision, "A commit that leaves the values as they are records nothing.");
        const auto *beforeBpm = firstNote();
        commit(fields()[BaseBpmField], editor_nodes::NumberText(state.Document().Pattern().baseBpm + 1));
        Check(firstNote() != beforeBpm, "The Base BPM field builds the chart again.");
        state.Undo();
        show();
        // A form made again (a new editor screen) is declared again: its fields show the document.
        {
            auto &again = frame.CreateChild("Editor.Metadata.Again");
            again.SetBounds({-640, -360, 1280, 720});
            EditorForm otherForm{theme, again};
            EditorModeForm otherModeForm{otherForm, theme, editor.view};
            mode.ShowMetadata(otherModeForm, state, texts);
            Visual2DNode *name = nullptr;
            int seen = 0;
            for (const auto &child : again.Children())
            {
                if (child->Name() == "Field.Box" && seen++ == static_cast<int>(NameField))
                    name = child->Children().back().get();
            }
            Check(name != nullptr && valueOf(name) == L"Song A", "A new form shows the document's values.");
            otherForm.Reset();
            show();
                    Check(valueOf(fields()[NameField]) == L"Song A", "Going back to the first form shows its values again.");
        }
        // An emptied form (new looks) is declared again: its fields are new nodes.
        form.Reset();
        show();
        all = fields();
        Check(valueOf(all[NameField]) == L"Song A" && valueOf(all[BaseBpmField]) == bpm,
              "A form declared again keeps the values.");
        form.Reset();
        std::cout << "Editor metadata form: values, commit, Chart by line and its neighbours passed." << std::endl;
    }

    // The Song column (EDIT-01.25): a chart opened with its YMM edits the song's values in the same form, left of the
    // pattern; the top bar's name follows at once.
    void TestMetadataSong(const UiTheme &theme, EditorUnderTest &editor, TextCatalog &texts,
                          const EditorActionContext &context)
    {
        Visual2DCanvas canvas{{1280, 720}};
        auto &frame = canvas.CreateNode(Anchor::Center, "Editor");
        auto &node = frame.CreateChild("Editor.Metadata");
        node.SetBounds({-640, -360, 1280, 720});
        EditorForm form{theme, node};
        EditorModeForm modeForm{form, theme, editor.view};
        EditorWorkspace &state = editor.state;
        const auto show = [&] { state.Mode().ShowMetadata(modeForm, state, texts); };
        const auto fields = [&node] {
            std::vector<Visual2DNode *> found;
            for (const auto &child : node.Children())
            {
                if (child->Name() == "Field.Box")
                    found.push_back(child->Children().back().get());
            }
            return found;
        };
        // The text a label or a button of the form shows; null for any other node.
        const auto textOf = [](const auto &child, const std::string_view name) -> const TextVisualComponent * {
            return child->Name() == name ? child->template GetComponent<TextVisualComponent>() : nullptr;
        };
        const auto reads = [&](const std::wstring_view text) {
            return std::ranges::any_of(node.Children(), [&](const auto &child) {
                const auto *label = textOf(child, "Label");
                return label != nullptr && label->Text() == text;
            });
        };
        const auto editLists = [&] {
            return std::ranges::count_if(node.Children(), [&](const auto &child) {
                const auto *label = textOf(child, "Button");
                return label != nullptr && label->Text() == texts.Get("Editor.editList");
            });
        };
        const auto submit = [&](Visual2DNode *field, const std::wstring &typed) {
            field->GetComponent<TextFieldComponent>()->SetText(typed);
            const auto answer = form.Handle(Action{field->Id(), Action::TextSubmitted{}, 0}, context);
            show();
            return answer;
        };
        // The pattern's ten fields, then the song's romanized title and artist, tags and audio file.
        constexpr std::size_t NameField = 0, RomanizedTitleField = 10, AudioField = 13;
        show();
        Check(fields().size() == 14 && editLists() == 3,
              "A chart with its YMM adds the four song fields and two lists.");
        Check(reads(L"\u6c34\u7389, Mizutama") && reads(L"Nanahira, Camellia"),
              "Title and Artist name every entry on one line.");
        const Rect songPlace = fields()[RomanizedTitleField]->Parent()->BoundsInCanvas();
        const Rect patternPlace = fields()[NameField]->Parent()->BoundsInCanvas();
        Check(songPlace.x + songPlace.width < patternPlace.x, "The Song column stands left of the Pattern column.");
        const auto answer = submit(fields()[RomanizedTitleField], L"Mizutama R");
        Check(answer.handled && !answer.refused, "A song field commits.");
        Check(state.Document().Music()->romanizedName == "Mizutama R" && state.Document().Dirty(),
              "A committed song value goes into the YMM as an unsaved edit.");
        Check(state.SongTitle() == L"\u6c34\u7389", "The top bar shows the first title in the first notation.");
        state.SetNotation(TextNotation::Romanized);
        Check(state.SongTitle() == L"Mizutama R", "The top bar follows the romanized title at once.");
        state.SetNotation(TextNotation::First);
        const auto refused = submit(fields()[AudioField], L"../elsewhere.mp3");
        Check(refused.refused && state.Document().Music()->audioFile == L"audio.mp3",
              "An audio path outside the Music folder is refused and changes nothing.");
        form.Reset();
        std::cout << "Editor metadata Song column: fields, lists, commit, top bar and refusal passed." << std::endl;
    }

    // The topmost press area wins; outside every area there is none; Begin drops them.
    void TestStage(const EditorActionContext &context)
    {
        EditorStage stage;
        int hit = 0;
        stage.Begin();
        stage.Region({0, 0, 100, 100}, [&hit](const EditorActionContext &) { hit = 1; });
        stage.Region({50, 50, 100, 100}, [&hit](const EditorActionContext &) { hit = 2; });
        stage.Finish();
        Check(stage.RegionCount() == 2, "Both areas are kept.");
        const auto top = stage.ActionAt({75, 75});
        Check(top.has_value(), "A point in two areas has an action.");
        (*top)(context);
        Check(hit == 2, "The area added last is the topmost.");
        (*stage.ActionAt({10, 10}))(context);
        Check(hit == 1, "A point in only the first area runs it.");
        Check(!stage.ActionAt({300, 300}), "Outside every area there is no action.");
        stage.Begin();
        Check(stage.RegionCount() == 0 && !stage.ActionAt({10, 10}), "A new build drops the areas.");
        std::cout << "Editor stage: topmost area, outside and new build passed." << std::endl;
    }
    // The Metadata BG box reads the file for the box on screen: a registration per size step, the same one for boxes
    // of one step.
    void TestCoveredImageFits(EditorView &view, ScreenVisual2DManager &visuals)
    {
        const std::filesystem::path background = L"covered-fit-bg.png";
        const std::size_t before = visuals.ImageCount();
        view.CoveredThumbnail({0, 0, 384, 216}, background, {}, {1, 1, 1, 1});
        view.CoveredThumbnail({0, 0, 384, 216}, background, {20, -10}, {1, 1, 1, 1});
        Check(visuals.ImageCount() == before + 1, "The Metadata BG is read once for its box, whatever its offset.");
        view.CoveredThumbnail({0, 0, 1200, 675}, background, {}, {1, 1, 1, 1});
        Check(visuals.ImageCount() == before + 2, "A box of another size step is read at that step.");
        std::cout << "Editor background reads: the Metadata BG at its box passed." << std::endl;
    }

    // The Metadata tab draws the chart BG in every build. A build's images stay leased until the next build ends, so
    // 300 builds draw the same handle with one lease (a lease ending early releases the picture, and the next build
    // reads it again as a new handle), and the view's end lets it go.
    void TestBuildImageLeases(ScreenVisual2DManager &visuals, const EngineServices &services, TextCatalog &texts,
                              const UiTheme &theme)
    {
        namespace fs = std::filesystem;
        const ScopedTestFolder fixture(fs::temp_directory_path() / L"youmu-editor-bg", L"leases");
        const auto songFolder = fixture.Path() / L"Artist - Song";
        const auto music = songFolder / L"Music/song.ymm";
        fs::create_directories(music.parent_path());
        fs::create_directories(songFolder / L"BG");
        std::ofstream(music, std::ios::binary) << "Version: 1\nFile: sample.wav\nMusic Name 1: Test\nArtist 1: Test\n";
        std::ofstream(songFolder / L"Music/sample.wav", std::ios::binary) << "fixture";
        std::ofstream(songFolder / L"BG/sky.png", std::ios::binary) << "fixture";
        const auto parsedMusic = ChartParser{}.ParseMusicFile(music);
        Check(parsedMusic.Succeeded(), "The BG fixture's YMM must parse.");
        GameplayLaunchRequest request;
        request.mode = "Taiko";
        request.songsRoot = fixture.Path();
        request.musicPath = songFolder / L"Music/sample.wav";
        request.editorNewDifficulty =
            std::make_shared<const SongCatalogEntry>(
                SongCatalogEntry{music, *request.musicPath, parsedMusic.document, {}});
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        EditorWorkspace state(skin, request);
        state.Initialize();
        auto pattern = state.Document().Pattern();
        pattern.name = "Leases";
        pattern.makers = {PatternMaker{"Tester"}};
        pattern.backgroundFile = "sky.png";
        Check(!state.Replace(std::move(pattern), state.Document().Effects()), "The BG fixture takes its pattern.");
        Check(!state.Save(), "The BG fixture's difficulty is created.");
        state.SelectTab(EditorTab::Metadata);
        const std::size_t leasesBefore = visuals.LiveLeases();
        ChartLoadWorkers previewWorkers; // Before the view, which borrows them.
        const auto view = std::make_unique<EditorView>(visuals, state, texts, skin, theme, previewWorkers);
        view->Initialize(services);
        view->Build();
        const std::size_t registrations = visuals.ImageCount();
        const std::size_t leases = visuals.LiveLeases();
        Check(leases > leasesBefore, "The Metadata tab leases the chart BG it draws.");
        // The chart BG's image: the one large 16:9 picture drawn (the box, filled whatever the renderer's sizes).
        const auto chartImage = [&visuals]() {
            std::uint64_t found{};
            std::size_t count{};
            ForEachTestCanvas(visuals, [&](const Visual2DCanvas &canvas) {
                const auto batches = canvas.BuildDrawList();
                ForEachDrawPrimitive(batches, [&](const DrawPacket &packet) {
                    const auto *const picture = std::get_if<ImagePacket>(&packet.content);
                    // The box is the Files column's width, about 297 at 1280 with four columns.
                    const bool wide = packet.bounds.width > 200 && packet.bounds.height > 0;
                    if (picture == nullptr || !wide)
                        return;
                    if (std::abs(packet.bounds.width / packet.bounds.height - 16.0F / 9) > .01F)
                        return;
                    found = picture->image.value;
                    ++count;
                });
            });
            return count == 1 ? found : std::uint64_t{};
        };
        const std::uint64_t drawnImage = chartImage();
        const bool drawn = drawnImage != 0;
        Check(drawn && visuals.LeaseCount(ImageHandle{drawnImage}) == 1,
              "The Metadata tab draws the chart BG it leases, held by one lease.");
        for (int frame = 0; drawn && frame < 300; ++frame)
        {
            state.RequestRebuild();
            view->Build();
            Check(chartImage() == drawnImage && visuals.LeaseCount(ImageHandle{drawnImage}) == 1,
                  "Every build draws the same lease of the chart BG; it is never read again.");
        }
        Check(visuals.ImageCount() == registrations && visuals.LiveLeases() == leases,
              "300 Metadata builds keep the same registrations and leases.");
        view->Shutdown();
        Check(visuals.LiveLeases() == leasesBefore, "The view's end lets the build images go.");
        std::cout << "Editor Metadata builds keep one lease of the chart BG passed." << std::endl;
    }
} // namespace

void TestEditorFoundation(ScreenVisual2DManager &visuals, const EngineServices &services, TextCatalog &texts)
{
    const BuiltInAssets assets = InstallTestAssets();
    const UiFonts fonts{assets};
    const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
    const UiTheme &theme = *themeOwner;
    // Before the workspace, which borrows it for playback until it goes.
    AudioSystem audio;
    AudioConfig config;
    config.preferredBackend = AudioOutputBackend::NoSound;
    std::string error;
    Check(Done(audio.Initialize(config, TestAudioMiddleware().backend, TestAudioMiddleware().clips), error), error.c_str());
    const auto editor = std::make_unique<EditorUnderTest>(assets, visuals, texts, theme);
    editor->state.Initialize();
    editor->state.InitializePlayback(audio);
    editor->view.Initialize(services);
    const EditorActionContext context{editor->view, editor->state, texts};
    TestRevisions(editor->state);
    TestFormField(theme, context);
    TestFormControls(theme, context);
    TestNumberCommit(context);
    TestEditorMessages(texts);
    TestFormReentry(theme, context);
    TestLeaveRules(theme, context);
    TestFormStress(theme);
    TestStage(context);
    TestShell(theme, *editor, texts, context);
    TestShellLayout(theme, *editor, texts);
    TestTransport(theme, *editor, texts, context);
    TestComposePlaces();
    TestPreviewSwitch(*editor);
    TestHeadsFollowTime(*editor, theme, texts);
    TestPreviewPane(visuals, texts);
    TestMetadataForm(theme, *editor, texts, context);
    TestCoveredImageFits(editor->view, visuals);
    editor->view.Shutdown();
    {
        // A chart opened with its song's YMM (the file need not exist: nothing is saved here).
        auto chart = MakeEditorPtr(EditorUnderTest::Pattern());
        MusicDocument music;
        music.sourcePath = std::filesystem::temp_directory_path() / L"YOUMU-song-column" / L"Music" / L"song.ymm";
        music.audioFile = L"audio.mp3";
        music.names = {"\xE6\xB0\xB4\xE7\x8E\x89", "Mizutama"};
        music.artists = {"Nanahira", "Camellia"};
        music.artistRoles = {"Vocal", "Composer"};
        chart->OpenMusic(std::move(music));
        const auto song = std::make_unique<EditorUnderTest>(assets, visuals, texts, theme, std::move(chart));
        song->state.Initialize();
        song->state.InitializePlayback(audio);
        song->view.Initialize(services);
        TestMetadataSong(theme, *song, texts, EditorActionContext{song->view, song->state, texts});
        song->view.Shutdown();
    }
    TestBuildImageLeases(visuals, services, texts, theme);
}
