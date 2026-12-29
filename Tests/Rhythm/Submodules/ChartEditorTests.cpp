#include "TestSupport.h"
#include "../../ChartFixtures.h"
#include <format>
#include <functional>

namespace tests
{
    namespace
    {
        void CheckSavedMetadataHistory()
        {
            TemporaryDirectory saved("youmu-metadata-history-save");
            PatternDocument pattern;
            pattern.sourcePath = saved.Path() / "metadata.ymp";
            pattern.name = "Before";
            auto document = MakeEditor(pattern);
            pattern.name = "After";
            RequireEdit(document.Replace(pattern, document.Effects()));
            RequireSaved(document.Save());
            const auto savedText = ChartEditor::WritePattern(document.Pattern());
            document.Undo();
            Require(document.Dirty() && document.Pattern().name == "Before" &&
                        document.Pattern().effectFile == "metadata.yme",
                    "Metadata undo must preserve the YME reference established by the first save.");
            document.Redo();
            Require(!document.Dirty() && ChartEditor::WritePattern(document.Pattern()) == savedText,
                    "Redo to a saved state must restore exactly the saved metadata, including automatic YME paths.");
        }

        // The editor has no Preview Time field: saving, other metadata edits and undo/redo keep the file's value,
        // and a replacement that drops it comes back on undo.
        void CheckPreviewTimeKept()
        {
            TemporaryDirectory saved("youmu-preview-time-save");
            PatternDocument pattern;
            pattern.sourcePath = saved.Path() / "preview.ymp";
            pattern.name = "Before";
            pattern.previewMilliseconds = 61234;
            auto document = MakeEditor(pattern);
            pattern.name = "After";
            RequireEdit(document.Replace(pattern, document.Effects()));
            RequireSaved(document.Save());
            const auto reread = ChartParser{}.ParsePatternFile(pattern.sourcePath);
            const bool named = reread.Succeeded() && reread.document.name == "After";
            Require(named && reread.document.previewMilliseconds == 61234,
                    "Saving after a metadata edit keeps the Preview Time in the file.");
            document.Undo();
            Require(document.Pattern().name == "Before" && document.Pattern().previewMilliseconds == 61234,
                    "Undoing a metadata edit keeps the Preview Time.");
            document.Redo();
            Require(document.Pattern().name == "After" && document.Pattern().previewMilliseconds == 61234,
                    "Redoing a metadata edit keeps the Preview Time.");
            PatternDocument without = document.Pattern();
            without.previewMilliseconds.reset();
            RequireEdit(document.Replace(without, document.Effects()));
            Require(!document.Pattern().previewMilliseconds, "A replacement without a Preview Time drops it.");
            document.Undo();
            Require(document.Pattern().previewMilliseconds == 61234, "Undo brings the dropped Preview Time back.");
        }

        // A placement that replaces existing notes is one edit: removal and insertion
        // undo/redo together, and a stale ID rejects the edit before anything changes.
        void CheckReplacingAddNote()
        {
            auto document = MakeEditor(PatternDocument{});
            RequireEdit(document.AddNote({0, {}}, 1));
            RequireEdit(document.AddNote({1, {}}, 11, MusicalPosition{2, {}}));
            const auto don = document.Notes().front().note.sourceOrder;
            const auto roll = document.FindNote(don + 1);
            Require(roll && roll->tail.has_value(), "The roll fixture must have both endpoints.");
            const std::array replaced{don, roll->tail->note.sourceOrder};
            RequireEdit(document.AddNote({0, {}}, 12, MusicalPosition{1, {1, 2}}, {}, replaced));
            const auto &notes = document.Notes();
            const bool replacedAll = !document.FindNote(don) && !document.FindNote(roll->head.note.sourceOrder);
            Require(replacedAll && notes.size() == 2 && notes.front().note.keyType == 12,
                    "Replacing placement must remove the Don and both roll endpoints and add only the new note.");
            document.Undo();
            Require(document.Notes().size() == 3 && document.FindNote(don) &&
                        document.FindNote(roll->head.note.sourceOrder)->tail.has_value(),
                    "One Undo must restore every replaced note and its long-note pairing.");
            document.Redo();
            Require(document.Notes().size() == 2 && !document.FindNote(don),
                    "Redo must apply the replacement as one action again.");

            const auto revision = document.Revision();
            const std::array stale{don};
            const auto rejected = document.AddNote({3, {}}, 1, {}, {}, stale);
            Require(rejected && rejected->message == "Replaced note no longer exists." &&
                        document.Revision() == revision,
                    "A stale replaced ID must reject the placement without changing the document.");
            Require(document.Notes().size() == 2,
                    "A stale replaced ID must reject the placement without changing the document.");
            const auto staleUpdate = document.UpdateNote(don, PatternNote{{3, {}}, 1}, {});
            Require(staleUpdate && staleUpdate->message == "Selected note no longer exists." &&
                        document.Revision() == revision,
                    "A stale selected ID must reject the property edit without changing the document.");
        }

        void CheckEditorHistory()
        {
            CheckSavedMetadataHistory();
            CheckPreviewTimeKept();
            CheckReplacingAddNote();
            auto bounded = MakeEditor(PatternDocument{});
            for (int i = 0; i < 40; ++i)
                RequireEdit(bounded.AddNote({0, {i, 64}}, 1));
            for (int i = 0; i < 32; ++i)
                bounded.Undo();
            Require(!bounded.CanUndo() && bounded.CanRedo() && bounded.Notes().size() == 8,
                    "History must retain exactly the latest 32 actions.");
            for (int i = 0; i < 32; ++i)
                bounded.Redo();
            Require(!bounded.CanRedo() && bounded.Notes().size() == 40, "Redo must restore all retained actions.");

            auto notes = MakeEditor(PatternDocument{});
            RequireEdit(notes.AddNote({0, {1, 4}}, 1));
            const auto id = notes.Notes().front().note.sourceOrder;
            notes.Undo();
            Require(!notes.Dirty() && notes.Notes().empty(), "Undo to the initial state restores clean status.");
            notes.Redo();
            auto changed = notes.Pattern();
            changed.notes.front().keyType = 2;
            RequireEdit(notes.Replace(changed, {}));
            notes.Undo();
            Require(notes.Notes().front().note.keyType == 1 && notes.FindNote(id).has_value(),
                    "Overwrite undo must restore the original Don and stable ID, not erase its slot.");
            notes.Redo();
            Require(notes.Notes().front().note.keyType == 2, "Overwrite redo must restore Kat.");
            notes.Undo();
            RequireEdit(notes.AddNote({0, {1, 2}}, 2));
            Require(!notes.CanRedo(), "A new edit after Undo must clear the abandoned redo branch.");

            auto timing = notes.Timing();
            timing.push_back({{}, TimingDirectiveType::Bpm, 240});
            RequireEdit(notes.ReplaceTiming(timing));
            EffectDocument effects;
            EffectCommand speed;
            speed.kind = MakeEffectKind(EffectCommandType::NoteSpeed);
            speed.beginValue = speed.endValue = 2;
            effects.commands.push_back(speed);
            RequireEdit(notes.ReplaceEffects(effects));
            const auto compiled = notes.Notes().front().timing;
            notes.Undo();
            Require(notes.Notes().front().scrollMultiplier == 1 && notes.Notes().front().timing == compiled,
                    "Effects undo must restore compiled scroll values without changing timing.");
            notes.Undo();
            Require(notes.Notes().front().timing.count() == 500'000, "Timing undo must restore note times.");
            const auto revision = notes.Revision();
            bool failed = false;
            try
            {
                RequireEdit(notes.ReplaceTiming({{{}, TimingDirectiveType::Bpm, -1}}));
            }
            catch (const std::invalid_argument &)
            {
                failed = true;
            }
            Require(failed && notes.Revision() == revision && notes.CanRedo(),
                    "A rejected edit must preserve document and redo history.");
            notes.Redo();
            notes.Redo();
            Require(notes.Notes().front().scrollMultiplier == 2 && notes.Notes().front().timing == compiled,
                    "Timing/effects redo must recompile the original values.");

            auto longNotes = MakeEditor(PatternDocument{});
            RequireEdit(longNotes.AddNote({0, {}}, 11, MusicalPosition{1, {}}));
            const auto head = longNotes.Notes().front().note.sourceOrder;
            longNotes.DeleteNote(head);
            longNotes.Undo();
            const auto restored = longNotes.FindNote(head);
            Require(restored && restored->tail.has_value() &&
                        NotesInTimeRange(longNotes, RhythmTime{500'000}, RhythmTime{600'000}).size() ==
                            2,
                    "Long-note undo must restore both endpoints and interval indices.");
            longNotes.Undo();
            Require(longNotes.Notes().empty(), "Undoing long-note insertion removes its entire pair.");
            longNotes.Redo();
            longNotes.Redo();
            Require(longNotes.Notes().empty(), "Long-note deletion redo must remove the restored pair.");

            TemporaryDirectory saved("youmu-history-save");
            PatternDocument pattern;
            pattern.sourcePath = saved.Path() / "history.ymp";
            auto document = MakeEditor(pattern);
            RequireEdit(document.AddNote({0, {}}, 1));
            RequireSaved(document.Save());
            RequireEdit(document.AddNote({0, {1, 4}}, 2));
            document.Undo();
            Require(!document.Dirty(), "Undo must recognize the most recently saved state.");
            document.Redo();
            Require(document.Dirty(), "Redo beyond the save point must mark the chart dirty.");
        }
    } // namespace
    // VisitNotes hands over what Notes() holds, in its order, after every kind of note edit.
    void TestChartNoteVisit()
    {
        PatternDocument pattern;
        pattern.baseBpm = 120;
        auto editor = MakeEditor(pattern);
        std::size_t checked{};
        const auto check = [&](const std::size_t expected) {
            // Visited first, so that the visit cannot lean on a copy Notes() made.
            std::vector<std::pair<std::size_t, int>> visited;
            editor.VisitNotes([&](const CompiledPatternNote &each) {
                visited.emplace_back(each.note.sourceOrder, each.note.actionType);
            });
            std::vector<std::pair<std::size_t, int>> copied;
            for (const auto &each : editor.Notes())
                copied.emplace_back(each.note.sourceOrder, each.note.actionType);
            Require(visited == copied && visited.size() == expected,
                    "VisitNotes must hand over the notes of Notes() in its order, at check " +
                        std::to_string(checked));
            ++checked;
        };
        check(0);
        RequireEdit(editor.AddNote({1, {}}, 1));
        RequireEdit(editor.AddNote({0, {1, 4}}, 2));
        check(2);
        RequireEdit(editor.AddNote({2, {}}, 11, MusicalPosition{3, {}}, {"8"}));
        check(4);
        editor.Undo();
        check(2);
        editor.Redo();
        check(4);
        std::size_t head{};
        editor.VisitNotes([&](const CompiledPatternNote &each) {
            if (each.note.keyType == 11 && each.note.actionType != LongNoteTailAction)
                head = each.note.sourceOrder;
        });
        editor.DeleteNote(head);
        check(2);
        editor.Undo();
        check(4);
    }

    void TestChartEditorIndices()
    {
        CheckEditorHistory();
        {
            ChartParser parser;
            const auto parsed = parser.ParsePattern("[Metadata]\nBG: abcd/bg1.png\noffset: 25.5, -40.25\n");
            const auto roundtrip = parser.ParsePattern(ChartEditor::WritePattern(parsed.document));
            Require(parsed.Succeeded() && roundtrip.Succeeded() && roundtrip.document.backgroundFile == "abcd/bg1.png",
                    "BG and engine-space offsets must round-trip independently of the YMP folder.");
            Require(roundtrip.document.backgroundOffsetX == 25.5 && roundtrip.document.backgroundOffsetY == -40.25,
                    "BG and engine-space offsets must round-trip independently of the YMP folder.");
            for (const auto text :
                 {"BG: ../outside.png", "BG: C:/outside.png", "offset: nan, 0", "offset: 1", "offset: 0, 1e300"})
                Require(!parser.ParsePattern(std::string("[Metadata]\n") + text).Succeeded(),
                        "Invalid BG paths/offsets must be rejected.");
        }

        {
            PatternDocument pattern;
            auto document = MakeEditor(pattern);
            const auto revision = document.Revision();
            // A value off the level grid is no JudgeLevel at all, so no edit can carry one.
            for (const double level : {0.0, 101.0, 50.001})
                Require(!JudgeLevel::From(level).has_value(), "Invalid JudgeLevel values must not make a level.");
            Require(document.Revision() == revision && document.Pattern().judgementLevel == 50,
                    "The document keeps its JudgeLevel.");
            pattern.judgementLevel = 50.25;
            RequireEdit(document.Replace(pattern, {}));
            Require(document.Pattern().judgementLevel == 50.25 && document.Pattern().judgementLevel.Format() == "50.25",
                    "Fractional JudgeLevel must be editable.");
        }
        {
            PatternDocument pattern;
            pattern.mode = "Taiko";
            pattern.notes = {{{0, {}}, 11, 1, {}, {"HitCount=3", "Custom=keep"}, {}, 10},
                             {{0, {1, 2}}, 11, 2, {}, {}, {}, 11},
                             {{2, {}}, 1, 0, {}, {}, {}, 12}};
            auto document = MakeEditor(pattern);
            auto selected = document.FindNote(11);
            Require(selected && selected->head.note.sourceOrder == 10 && selected->tail->note.sourceOrder == 11,
                    "Tail selection must resolve a stable head/tail pair.");
            auto head = selected->head.note;
            head.keyType = 17;
            head.position = {1, {1, 4}};
            head.extraData = {"Action=Kat", "TickDivision=64", "Custom=keep"};
            RequireEdit(document.UpdateNote(11, head, MusicalPosition{1, {3, 4}}));
            selected = document.FindNote(10);
            Require(selected->head.note.sourceOrder == 10 && selected->tail->note.sourceOrder == 11 &&
                    selected->tail->note.keyType == 17,
                    "Property edits must preserve IDs/unrelated notes and update both endpoints and range indices.");
            Require(document.FindNote(12)->head.note.position.measure == 2 && NotesInMeasures(document, 0, 1).empty() &&
                    NotesInMeasures(document, 1, 2).size() == 2,
                    "Property edits must preserve IDs/unrelated notes and update both endpoints and range indices.");
            const auto revision = document.Revision();
            auto invalid = selected->head.note;
            invalid.hitSound = "undefined";
            bool rejected = false;
            try
            {
                RequireEdit(document.UpdateNote(10, invalid, selected->tail->note.position));
            }
            catch (const std::invalid_argument &)
            {
                rejected = true;
            }
            Require(rejected && document.Revision() == revision && document.FindNote(10)->head.note.hitSound.empty(),
                    "An invalid property edit must preserve the document and revision.");
            rejected = false;
            try
            {
                RequireEdit(document.UpdateNote(10, selected->head.note, selected->head.note.position));
            }
            catch (const std::invalid_argument &)
            {
                rejected = true;
            }
            Require(rejected && document.Revision() == revision, "A zero-duration property edit must be atomic.");
            const auto reparsed =
                ChartParser{}.ParsePattern(ChartEditor::WritePattern(document.Pattern()));
            Require(reparsed.Succeeded() && reparsed.document.notes[0].extraData == head.extraData,
                    "Updated note options must survive serialization.");
            head.keyType = 2;
            RequireEdit(document.UpdateNote(10, head, {}));
            Require(!document.FindNote(11) && !document.FindNote(10)->tail && document.FindNote(12),
                    "Converting a long note to a tap must remove only its tail.");
            head.keyType = 11;
            RequireEdit(document.UpdateNote(10, head, MusicalPosition{1, {3, 4}}));
            Require(document.FindNote(10)->tail->note.sourceOrder > 12,
                    "Converting a tap back to a long note must not reuse the old tail ID.");
        }

        {
            PatternDocument source;
            source.baseBpm = 120;
            source.notes = {{{0, {}}, 11, 1, {}, {}, {}, 90}, {{10, {}}, 11, 2, {}, {}, {}, 2}};
            auto indexed = MakeEditor(source);
            Require(
                NotesInMeasures(indexed, 4, 5).size() == 2 &&
                    NotesInTimeRange(indexed, RhythmTime{8'000'000}, RhythmTime{9'000'000}).size() == 2,
                "Viewport queries must retain long notes whose endpoints both lie outside, regardless of ID order.");
            RequireEdit(indexed.AddNote({5, {1, 4}}, 1));
            const auto addedId = NotesInMeasures(indexed, 5, 6)[1]->note.sourceOrder;
            indexed.DeleteNote(addedId);
            RequireEdit(indexed.Replace(indexed.Pattern(), indexed.Effects()));
            RequireEdit(indexed.AddNote({5, {1, 4}}, 2));
            Require(indexed.Pattern().notes[1].sourceOrder > addedId,
                    "Deleting and recompiling must not reuse IDs of removed notes.");
            const auto audioRevision = indexed.AudioSourceRevision();
            const auto oldTime = NotesInMeasures(indexed, 5, 6)[1]->timing;
            auto changed = indexed.Pattern();
            changed.timing.push_back({{1, {}}, TimingDirectiveType::Bpm, 240});
            changed.timing.push_back({{2, {}}, TimingDirectiveType::DelayMilliseconds, -100});
            RequireEdit(indexed.Replace(changed, indexed.Effects()));
            Require(NotesInMeasures(indexed, 5, 6)[1]->timing < oldTime && indexed.AudioSourceRevision() == audioRevision,
                    "BPM/delay edits must update time indices without invalidating unchanged audio sources.");
            const auto revisionBeforeFailure = indexed.Revision();
            bool rejectedEnd = false;
            try
            {
                RequireEdit(indexed.AddNote({1, {}}, 11, MusicalPosition{-1, {}}));
            }
            catch (const std::invalid_argument &)
            {
                rejectedEnd = true;
            }
            Require(rejectedEnd && indexed.Revision() == revisionBeforeFailure,
                    "Failed insertion must leave trees and revision unchanged.");
            indexed.DeleteNote(2);
            Require(indexed.Pattern().notes.size() == 1,
                    "Deleting a long tail must remove its paired head while preserving the normal note.");
            changed = indexed.Pattern();
            auto soundEffects = indexed.Effects();
            soundEffects.hitSounds.emplace("custom", "custom.wav");
            RequireEdit(indexed.Replace(changed, soundEffects));
            Require(indexed.AudioSourceRevision() == audioRevision + 1,
                    "Changing a sound source must invalidate audio file resolution.");
            EffectDocument effects;
            EffectCommand speed;
            speed.kind = MakeEffectKind(EffectCommandType::NoteSpeed);
            speed.beginValue = speed.endValue = .5;
            effects.commands.push_back(speed);
            RequireEdit(indexed.Replace(indexed.Pattern(), effects));
            auto copied = indexed;
            RequireEdit(indexed.Replace(indexed.Pattern(), {}));
            Require(EffectValueOf(copied, EffectCommandType::NoteSpeed, {3, {}}) == .5,
                    "Copied event trees must own independent effect lookup pointers.");
        }
    }

    void TestChartEditingAndSave()
    {

        PatternDocument p;
        p.baseBpm = 120;
        p.makers = {PatternMaker{"테스트", "Test"}, PatternMaker{"둘째", "Second"}};
        p.tags = {"editor"};
        auto editor = MakeEditor(p);
        RequireEdit(editor.AddNote({0, {1, 4}}, 1));
        RequireEdit(editor.AddNote({0, {3, 4}}, 11, MusicalPosition{1, {3, 4}}, {"8"}));
        RequireEdit(editor.SetMeasureLength(0, {2, 4}));
        Require(editor.Pattern().notes[0].position == MusicalPosition{0, {1, 4}} &&
                    editor.Pattern().notes[1].position == MusicalPosition{1, {1, 4}},
                "Only overflowing note positions must carry into later measures with exact "
                "remainders.");
        auto collapsed = MakeEditor(p);
        RequireEdit(collapsed.AddNote({0, {3, 4}}, 11, MusicalPosition{1, {1, 4}}));
        bool rejected = false;
        try
        {
            RequireEdit(collapsed.SetMeasureLength(0, {2, 4}));
        }
        catch (const std::invalid_argument &)
        {
            rejected = true;
        }
        Require(rejected && collapsed.Timeline().MeasureLength(0) == Rational{1, 1} &&
                    collapsed.Pattern().notes.front().position == MusicalPosition{0, {3, 4}},
                "A collapsed long-note pair must reject the whole signature edit without altering "
                "the source.");
        editor.DeleteNote(1);
        Require(editor.Pattern().notes.size() == 1, "Deleting a long-note head must also remove its matching tail.");
        const auto &timeline = editor.Timeline();
        for (const Rational beat : {Rational{1, 3}, Rational{1, 1}, Rational{1000, 3}})
            Require(timeline.PositionToWholeNotes(timeline.PositionAtWholeNotes(beat)) == beat,
                    "Prefix sum inverse must remain exact, including extrapolated measures.");

        {
            PatternDocument variable;
            variable.timing = {{{1, {}}, TimingDirectiveType::MeasureLength, 0, {3, 4}},
                               {{1, {1, 4}}, TimingDirectiveType::Bpm, 240},
                               {{2, {1, 4}}, TimingDirectiveType::DelayMilliseconds, 250}};
            const auto indexed = MakeTimeline(variable);
            const MusicalPosition first{0, {3, 4}}, last{2, {1, 4}};
            const auto distance = indexed.TryWholeNotes(last)->TrySubtract(*indexed.TryWholeNotes(first));
            Require(distance == Rational{5, 4} && indexed.AddWholeNotes(first, *distance) == last &&
                        indexed.AddWholeNotes(last, -*distance) == first,
                    "Musical addition/subtraction must cross changing measures exactly without BPM/delay distortion.");
            Require(indexed.Compile(indexed.AddWholeNotes({1, {1, 4}}, {1, 4})).count() -
                            indexed.Compile({1, {1, 4}}).count() ==
                        250'000,
                    "Only the final microsecond conversion applies the indexed BPM.");
            Require(std::holds_alternative<EditError>(indexed.TryAddWholeNotes({}, {-1, 4})),
                    "Musical subtraction before the first measure must be rejected.");
        }

        auto pattern = editor.Pattern();

        pattern.timing.push_back({{0, {1, 4}}, TimingDirectiveType::Bpm, 240});
        EffectDocument effects;
        effects.hitSounds["1"] = "Sounds/pop.wav";
        EffectCommand speed;
        speed.kind = MakeEffectKind(EffectCommandType::NoteSpeed);
        speed.beginValue = 1;
        speed.endValue = 2;
        speed.curve = AutomationCurve::Linear;
        speed.endPosition = MusicalPosition{1, {0, 1}};
        effects.commands.push_back(speed);
        effects.hitSoundChanges.push_back({{1, {1, 4}}, "1", 2});
        RequireEdit(editor.Replace(pattern, effects));
        const auto revision = editor.Revision();
        RequireEdit(editor.Replace(pattern, effects));
        Require(editor.Revision() == revision + 1, "Edits must invalidate dependent editor caches exactly once.");
        Require(std::abs(editor.Notes()[0].scrollMultiplier - (5.0 / 3.0)) < 1e-9,
                "Note speed must interpolate by compiled elapsed time across a "
                "BPM change.");
        const auto beforeRevision = editor.Revision();
        const auto beforeDirty = editor.Dirty();
        const auto beforePattern = ChartEditor::WritePattern(editor.Pattern());
        const auto beforeEffects = ChartEditor::WriteEffects(editor.Effects());
        const auto beforeTime = editor.Notes().front().timing;
        auto invalidEffects = effects;
        invalidEffects.commands.front().beginValue = 0;
        bool invalidRejected = false;
        try
        {
            RequireEdit(editor.Replace(pattern, invalidEffects));
        }
        catch (const std::invalid_argument &)
        {
            invalidRejected = true;
        }
        Require(invalidRejected && editor.Revision() == beforeRevision && editor.Dirty() == beforeDirty,
                "Failed candidate validation must preserve document, revision, dirty state and compiled caches.");
        Require(ChartEditor::WritePattern(editor.Pattern()) == beforePattern &&
                ChartEditor::WriteEffects(editor.Effects()) == beforeEffects &&
                editor.Notes().front().timing == beforeTime,
                "Failed candidate validation must preserve document, revision, dirty state and compiled caches.");
        Require(std::abs(editor.Notes().front().scrollMultiplier - (5.0 / 3.0)) < 1e-9,
                "Failed candidate validation must preserve document, revision, dirty state and compiled caches.");
        auto serialized = ChartEditor::WriteEffects(effects);
        const auto parsedEffects = ChartParser{}.ParseEffect(serialized);
        Require(parsedEffects.Succeeded() && parsedEffects.document.commands[0].endPosition == speed.endPosition &&
                    parsedEffects.document.hitSoundChanges.size() == 1,
                "YME regions and indexed hit sound changes must round-trip.");

        TemporaryDirectory directory("youmu-editor");
        pattern.sourcePath = directory.Path() / "edited.ymp";
        RequireEdit(editor.Replace(pattern, effects));
        RequireSaved(editor.Save());
        auto yme = pattern.sourcePath;
        yme.replace_extension(".yme");
        Require(std::filesystem::exists(yme) && !editor.Dirty(),
                "Save must produce adjacent YMP/YME and clear dirty state.");
        const auto parsed = ChartParser{}.ParsePatternFile(pattern.sourcePath);
        Require(parsed.Succeeded() && parsed.document.notes.size() == pattern.notes.size() &&
                parsed.document.makers == pattern.makers,
                "Saving must preserve Unicode metadata, hit sound table and exact compiled note "
                "timing.");
        Require(ChartParser{}.ParseEffectFile(yme).document.hitSounds == effects.hitSounds &&
                MakeTimeline(parsed.document).CompileNotes(parsed.document)[0].timing == editor.Notes()[0].timing,
                "Saving must preserve Unicode metadata, hit sound table and exact compiled note "
                "timing.");
        RequireSaved(editor.Save());
        auto backup = pattern.sourcePath;
        backup += L".editor.bak";
        Require(!std::filesystem::exists(backup), "Successful save must clean its own backup.");
    }

    // The read-only views are made once after an edit, when read, so an edit and the read that follows cost O(notes).
    // Edits are made as a drag makes them (a note moves), reading the views after each, on a chart far larger than any
    // real one. The time of one edit is judged by how it grows with the chart, not by a fixed budget, so a slow or busy
    // PC does not fail it: 8x the notes cost about 8x as much (linear), far under 64x (quadratic).
    class EditedChart final
    {
      public:
        explicit EditedChart(const int noteCount) : noteCount_(noteCount), editor_(MakeEditor(Pattern(noteCount)))
        {
            Require(editor_.Notes().size() == static_cast<std::size_t>(noteCount) &&
                        editor_.Pattern().notes.size() == static_cast<std::size_t>(noteCount),
                    "A big chart shows all of its notes.");
        }
        // The time of each of `edits` more edits, in milliseconds. Each moves a note past the end of the chart, to a
        // measure no earlier edit used.
        [[nodiscard]] double Edit(const int edits)
        {
            using Clock = std::chrono::steady_clock;
            const auto begin = Clock::now();
            for (int i = 0; i < edits; ++i, ++edited_)
            {
                const std::size_t id = static_cast<std::size_t>((edited_ * 37) % noteCount_);
                const auto found = editor_.FindNote(id);
                Require(found.has_value(), "A note of the big chart is found.");
                PatternNote moved = found->head.note;
                moved.position = {noteCount_ / 4 + 1 + edited_, {0, 1}};
                RequireEdit(editor_.UpdateNote(id, moved, {}));
                Require(editor_.Notes().size() == static_cast<std::size_t>(noteCount_) &&
                            editor_.Pattern().notes.size() == static_cast<std::size_t>(noteCount_),
                        "An edit keeps the views whole.");
            }
            const std::chrono::duration<double, std::milli> spent = Clock::now() - begin;
            return spent.count() / edits;
        }
        [[nodiscard]] bool InOrder() const
        {
            const auto &notes = editor_.Notes();
            return std::ranges::is_sorted(notes, {}, &CompiledPatternNote::timing);
        }

      private:
        [[nodiscard]] static PatternDocument Pattern(const int noteCount)
        {
            PatternDocument pattern;
            pattern.baseBpm = 120;
            for (int i = 0; i < noteCount; ++i)
            {
                PatternNote note{{i / 4, {i % 4, 4}}, 1};
                note.sourceOrder = static_cast<std::size_t>(i);
                pattern.notes.push_back(std::move(note));
            }
            return pattern;
        }

        int noteCount_;
        int edited_{};
        ChartEditor editor_;
    };

    namespace
    {
        // Every note of the editor in time order, and each one's speed.
        [[nodiscard]] std::vector<const CompiledPatternNote *> AllNotes(const ChartEditor &editor)
        {
            return NotesInTimeRange(editor, RhythmTime{-1'000'000'000}, RhythmTime{1'000'000'000'000});
        }
        [[nodiscard]] std::vector<double> Speeds(const ChartEditor &editor)
        {
            std::vector<double> speeds;
            for (const auto &note : editor.Notes())
                speeds.push_back(note.scrollMultiplier);
            return speeds;
        }
        // The time order reads the notes the editor holds (as FindNote finds them by ID): each at its compiled time,
        // in time order.
        [[nodiscard]] bool TimeOrderHolds(const ChartEditor &editor)
        {
            const auto notes = AllNotes(editor);
            bool holds = notes.size() == editor.Notes().size();
            for (std::size_t i = 0; holds && i < notes.size(); ++i)
            {
                const auto &note = *notes[i];
                const auto found = editor.FindNote(note.note.sourceOrder);
                const bool isHead = found && found->head.note.sourceOrder == note.note.sourceOrder;
                const CompiledPatternNote *held = isHead ? &found->head : nullptr;
                if (!isHead && found && found->tail)
                    held = &*found->tail;
                holds = held != nullptr && held->note.position == note.note.position && held->timing == note.timing;
                holds = holds && note.timing == editor.Timeline().Compile(note.note.position);
                holds = holds && (i == 0 || notes[i - 1]->timing <= note.timing);
            }
            return holds;
        }
    } // namespace

    // Delete, Undo and Redo of effects alone keep every note where it is (the same objects: nothing is compiled
    // again) and change only the notes' speeds; Undo and Redo bring back exactly the effects and speeds of each state.
    // The time order borrows the notes, so after note edits, a copy and a timing edit it still reads the notes held.
    void TestEffectHistoryKeepsNotes()
    {
        PatternDocument pattern;
        pattern.baseBpm = 120;
        for (int i = 0; i < 64; ++i)
        {
            PatternNote note{{i / 4, {i % 4, 4}}, 1 + i % 2};
            note.sourceOrder = static_cast<std::size_t>(i);
            pattern.notes.push_back(std::move(note));
        }
        EffectDocument effects;
        for (int measure = 0; measure < 16; ++measure)
        {
            EffectCommand speed;
            speed.kind = MakeEffectKind(EffectCommandType::NoteSpeed);
            speed.position = {measure, {}};
            speed.beginValue = speed.endValue = 1 + measure * .25;
            effects.commands.push_back(speed);
        }
        auto editor = MakeEditor(pattern, effects);
        // A roll goes in through the note patch, and with it into the time order.
        RequireEdit(editor.AddNote({20, {}}, 11, MusicalPosition{21, {}}));
        Require(TimeOrderHolds(editor), "A note edit puts its notes in the time order.");
        const auto notes = AllNotes(editor);
        const auto speeds = Speeds(editor);
        const auto text = ChartEditor::WriteEffects(editor.Effects());

        auto fewer = editor.Effects();
        std::erase_if(fewer.commands, [](const auto &command) {
            return command.position.measure >= 4 && command.position.measure <= 12;
        });
        RequireEdit(editor.ReplaceEffects(fewer));
        const auto fewerSpeeds = Speeds(editor);
        const auto fewerText = ChartEditor::WriteEffects(editor.Effects());
        const auto atMeasure = [&editor](const std::int64_t measure) {
            return NotesInMeasures(editor, measure, measure + 1).front()->scrollMultiplier;
        };
        Require(AllNotes(editor) == notes && atMeasure(8) == 1.75 && atMeasure(13) == 4.25,
                "Deleting effects keeps the notes and gives them the speed now in effect.");
        for (int round = 0; round < 3; ++round)
        {
            const auto revision = editor.Revision();
            editor.Undo();
            Require(AllNotes(editor) == notes && Speeds(editor) == speeds && editor.Revision() > revision,
                    "Undo of an effect edit keeps the notes and brings their speeds back.");
            Require(ChartEditor::WriteEffects(editor.Effects()) == text && editor.CanRedo(),
                    "Undo of an effect edit brings the effects back exactly.");
            editor.Redo();
            Require(AllNotes(editor) == notes && Speeds(editor) == fewerSpeeds &&
                        ChartEditor::WriteEffects(editor.Effects()) == fewerText,
                    "Redo of an effect edit keeps the notes and brings the edit back.");
        }
        Require(TimeOrderHolds(editor), "Effect history keeps the time order.");

        // The roll's edit and its Undo patch the notes; the time order follows both.
        editor.Undo();
        editor.Undo();
        Require(TimeOrderHolds(editor) && editor.Notes().size() == 64, "Undo of a note edit leaves the time order whole.");
        editor.Redo();
        editor.Redo();
        Require(TimeOrderHolds(editor) && editor.Notes().size() == 66, "Redo of a note edit leaves the time order whole.");
        // A copy reads its own notes; the original's next edit leaves the copy as it was.
        const auto copy = editor;
        RequireEdit(editor.ReplaceEffects({}));
        Require(TimeOrderHolds(copy) && AllNotes(copy) != AllNotes(editor) && Speeds(copy) == fewerSpeeds,
                "A copy's time order reads the copy's notes.");
        // A timing edit moves the notes in place; its Undo makes the chart again.
        RequireEdit(editor.ReplaceTiming({{{8, {}}, TimingDirectiveType::Bpm, 240}}));
        Require(TimeOrderHolds(editor) && AllNotes(editor).size() == 66, "A timing edit keeps the time order.");
        editor.Undo();
        Require(TimeOrderHolds(editor) && editor.Timing().empty(), "Undo of a timing edit keeps the time order.");
    }

    namespace
    {
        // A chart of `noteCount` taps with speed effects, as big charts have them.
        [[nodiscard]] ChartEditor MakeBigEditor(const int noteCount)
        {
            PatternDocument pattern;
            pattern.baseBpm = 120;
            pattern.name = "Oni";
            for (int i = 0; i < noteCount; ++i)
            {
                PatternNote note{{i / 4, {i % 4, 4}}, 1 + i % 2};
                note.sourceOrder = static_cast<std::size_t>(i);
                pattern.notes.push_back(std::move(note));
            }
            EffectDocument effects;
            for (int measure = 0; measure < noteCount / 4; measure += 16)
            {
                EffectCommand speed;
                speed.position = {measure, {}};
                speed.kind = MakeEffectKind(EffectCommandType::ScrollSpeed);
                speed.beginValue = speed.endValue = 1.5;
                effects.commands.push_back(speed);
            }
            return MakeEditor(std::move(pattern), std::move(effects));
        }
        // Where the editor keeps its first note: a header edit keeps the note trees, a whole replacement makes new
        // ones.
        [[nodiscard]] const CompiledPatternNote *FirstNote(const ChartEditor &editor)
        {
            std::vector<const CompiledPatternNote *> notes;
            editor.NotesInMeasures(0, 1, notes);
            Require(!notes.empty(), "The chart has a first note.");
            return notes.front();
        }
        // One metadata field: how the form changes it, and whether that edit may leave the notes as they are.
        struct HeaderField
        {
            const char *name;
            std::function<void(PatternDocument &)> change;
            bool headerOnly;
        };
        [[nodiscard]] std::vector<HeaderField> HeaderFields()
        {
            return {
                {"name", [](auto &p) { p.name = "Edited"; }, true},
                {"romanized name", [](auto &p) { p.romanizedName = "Edited"; }, true},
                {"makers", [](auto &p) { p.makers = {{"A", "a"}, {"B", ""}}; }, true},
                {"tags", [](auto &p) { p.tags = {"one", "two"}; }, true},
                {"BG file", [](auto &p) { p.backgroundFile = "bg/back.png"; }, true},
                {"BG x", [](auto &p) { p.backgroundOffsetX = 12.5; }, true},
                {"BG y", [](auto &p) { p.backgroundOffsetY = -3; }, true},
                {"JudgeLevel", [](auto &p) { p.judgementLevel = JudgeLevel{65}; }, false},
                {"Base BPM", [](auto &p) { p.baseBpm = 150; }, false},
                {"pattern offset", [](auto &p) { p.patternOffsetMilliseconds = 25; }, false},
            };
        }
        // What a chart editor shows: its files' text and every compiled note's time and speed.
        [[nodiscard]] std::string Shown(const ChartEditor &editor)
        {
            auto shown = ChartEditor::WritePattern(editor.Pattern()) + ChartEditor::WriteEffects(editor.Effects());
            for (const auto &note : editor.Notes())
                shown += std::format("{}:{}:{} ", note.note.sourceOrder, note.timing.count(), note.scrollMultiplier);
            return shown;
        }
    } // namespace

    // Metadata the play never reads (names, makers, tags, the BG) goes in through ReplaceHeader, which keeps the note
    // trees; JudgeLevel, Base BPM and the offset only through Replace, which builds the whole chart, and
    // ReplaceHeader refuses them. Either way the editor ends as one built from the edited chart, and Undo/Redo, the
    // unsaved mark and the revision follow each edit; Undo and Redo of a header edit change the header alone.
    void TestMetadataHeaderEdits()
    {
        auto editor = MakeBigEditor(400);
        std::vector<std::string> states{Shown(editor)};
        std::vector<bool> headerSteps;
        for (const auto &field : HeaderFields())
        {
            const std::string name = field.name;
            const auto *first = FirstNote(editor);
            const auto revision = editor.Revision();
            auto pattern = editor.Pattern();
            field.change(pattern);
            const auto built = MakeEditor(pattern, editor.Effects());
            if (field.headerOnly)
                RequireEdit(editor.ReplaceHeader(pattern));
            else
            {
                const auto before = Shown(editor);
                const auto refused = editor.ReplaceHeader(pattern);
                Require(refused && Shown(editor) == before, "ReplaceHeader refuses the " + name + " edit.");
                Require(editor.Revision() == revision, "A refused " + name + " edit changes nothing.");
                RequireEdit(editor.Replace(pattern, editor.Effects()));
            }
            Require((FirstNote(editor) == first) == field.headerOnly, "The " + name + " edit takes the expected path.");
            Require(Shown(editor) == Shown(built),
                    "The " + name + " edit leaves the editor as one built from the edited chart.");
            Require(editor.Revision() == revision + 1 && editor.Dirty() && editor.CanUndo(),
                    "The " + name + " edit is one revision and one Undo step.");
            states.push_back(Shown(editor));
            headerSteps.push_back(field.headerOnly);
        }
        for (std::size_t step = headerSteps.size(); step-- > 0;)
        {
            const auto *first = FirstNote(editor);
            editor.Undo();
            Require(Shown(editor) == states[step], "Undo goes back one metadata edit at a time.");
            Require((FirstNote(editor) == first) == headerSteps[step],
                    "Undo of a header edit changes the header alone.");
        }
        Require(!editor.Dirty() && !editor.CanUndo(), "Undo of every edit is the opened chart, unchanged.");
        for (std::size_t step = 0; step < headerSteps.size(); ++step)
        {
            const auto *first = FirstNote(editor);
            editor.Redo();
            Require(Shown(editor) == states[step + 1], "Redo goes forward one metadata edit at a time.");
            Require((FirstNote(editor) == first) == headerSteps[step],
                    "Redo of a header edit changes the header alone.");
        }

        // The header checks what the whole chart checks of those fields, and a refused edit changes nothing.
        auto escaping = editor.Pattern();
        escaping.backgroundFile = "../outside.png";
        const auto before = Shown(editor);
        const auto revision = editor.Revision();
        const auto refused = editor.ReplaceHeader(escaping);
        Require(refused && refused->message.starts_with("Background requires"),
                "A BG outside the BG folder is refused.");
        Require(Shown(editor) == before && editor.Revision() == revision, "A refused edit changes nothing.");
        // ReplaceHeader reads no note: a note in its document stays as the editor has it.
        auto both = editor.Pattern();
        both.name = "Both";
        both.notes.front().keyType = 2;
        const auto keyType = editor.Pattern().notes.front().keyType;
        RequireEdit(editor.ReplaceHeader(both));
        Require(editor.Pattern().name == "Both" && editor.Pattern().notes.front().keyType == keyType,
                "ReplaceHeader takes the name and leaves the notes.");
    }

    // A name typed into a 20,000-note chart: timed against the whole replacement, and 1,000 names in a row keep the
    // history bounded and the last name.
    void TestMetadataHeaderEditCost()
    {
        constexpr int Notes = 20'000, Names = 1'000;
        auto editor = MakeBigEditor(Notes);
        using Clock = std::chrono::steady_clock;
        const auto timed = [&](const std::function<std::optional<EditError>(PatternDocument)> &write, const int edits)
        {
            const auto begin = Clock::now();
            for (int i = 0; i < edits; ++i)
            {
                auto pattern = editor.Pattern();
                pattern.name += std::to_string(i);
                RequireEdit(write(std::move(pattern)));
            }
            const std::chrono::duration<double, std::milli> spent = Clock::now() - begin;
            return spent.count() / edits;
        };
        const double whole = timed([&](PatternDocument p) {
            p.patternOffsetMilliseconds += 1;
            return editor.Replace(std::move(p), editor.Effects());
        }, 20);
        const double header = timed([&](PatternDocument p) { return editor.ReplaceHeader(std::move(p)); }, Names);
        std::cout << "Metadata edit at " << Notes << " notes: name " << header << " ms, offset (whole chart) " << whole
                  << " ms per edit.\n";
        Require(editor.Pattern().name.ends_with(std::to_string(Names - 1)) && editor.Notes().size() == Notes,
                "After 1,000 names the chart keeps the last one and every note.");
        int undone = 0;
        for (; editor.CanUndo(); ++undone)
            editor.Undo();
        Require(undone == 32, "The history keeps its last 32 edits.");
    }

    void TestChartEditCost()
    {
        // Both charts are larger than the CPU caches, so a build running beside the test slows them alike; with the
        // smaller one inside a cache, the larger alone slowed and the ratio drifted toward the limit.
        constexpr int SmallNotes = 10'000;
        constexpr int LargeNotes = 80'000;
        // The two charts are edited in turn, a few edits at a time, and each one's median time is compared: a moment
        // of load on a busy PC slows a round or two of either chart, not the median. An unoptimized build takes
        // fewer rounds to stay short (this project's Release does not define NDEBUG; a Debug build's runtime defines
        // _DEBUG).
#if defined(_DEBUG)
        constexpr int Rounds = 5, EditsPerRound = 4;
#else
        constexpr int Rounds = 15, EditsPerRound = 10;
#endif
        // The chart is 8x bigger: linear is about 8 (12 here, 16 at most with a build running beside the test),
        // quadratic is 64.
        constexpr double MaxGrowth = 20;
        EditedChart smallChart(SmallNotes), largeChart(LargeNotes);
        std::vector<double> small, large;
        for (int round = 0; round < Rounds; ++round)
        {
            small.push_back(smallChart.Edit(EditsPerRound));
            large.push_back(largeChart.Edit(EditsPerRound));
        }
        const auto median = [](std::vector<double> values) {
            std::ranges::sort(values);
            return values[values.size() / 2];
        };
        const double growth = median(large) / median(small);
        std::cout << "Chart edit cost (median of " << Rounds << " rounds of " << EditsPerRound << " edits): "
                  << median(small) << " ms per edit at " << SmallNotes << " notes, " << median(large) << " ms at "
                  << LargeNotes << " notes (x" << growth << ").\n";
        Require(smallChart.InOrder() && largeChart.InOrder(), "After many edits the compiled notes stay in time order.");
        Require(growth < MaxGrowth, "An edit of a chart 8x as big must cost far under 64x as much.");
    }
} // namespace tests
