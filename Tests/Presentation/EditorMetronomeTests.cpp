#include "EditorMetronomeTests.h"
#include "Editing/ChartEditor.h"
#include "EditorScene/Submodules/EditorMetronome.h"
#include "TestAssets.h"
#include <algorithm>
#include <stdexcept>
#include "../ChartFixtures.h"

void TestEditorMetronome()
{

    const auto check = [](bool ok, const char *message)
    {
        if (!ok)
            throw std::runtime_error(message);
    };
    // An edit the test expects the document to take; a refusal fails the test with its reason.
    const auto accept = [](std::optional<EditError> refused)
    {
        if (refused)
            throw std::runtime_error(refused->message);
    };
    PatternDocument pattern;
    pattern.patternOffsetMilliseconds = 100;
    pattern.timing = {{{0, {1, 2}}, TimingDirectiveType::Bpm, 240},
                      {{0, {3, 4}}, TimingDirectiveType::DelayMilliseconds, 250}};
    auto document = MakeEditor(pattern, {}, RhythmDuration{100'000});
    const std::map<std::string, std::filesystem::path> files{{"Music", "music"}, {"Don", "don"}};
    const std::vector<AudioMarker> hits{{.25, "Don"}};
    const BuiltInAssets assets = InstallTestAssets();
    const SkinSetSelection skin{assets};
    EditorMetronome metronome;
    accept(metronome.Prepare(skin, document, {1, document.Revision()}, 4, files, 1, hits));
    check(metronome.Cues().size() == 1 && metronome.Files().size() == 4,
          "Disabled metronome adds sources, but no playback or analysis hits.");
    check(metronome.Beats().size() >= 5 && metronome.Beats()[0].seconds == .2 && metronome.Beats()[1].seconds == .7,
          "Click timing must reflect BPM, delay, chart/global offsets and measure accents.");
    check(metronome.Beats()[2].seconds == 1.2 && metronome.Beats()[3].seconds == 1.7 &&
          metronome.Beats()[4].seconds == 1.95,
          "Click timing must reflect BPM, delay, chart/global offsets and measure accents.");
    check(metronome.Beats()[0].accent && !metronome.Beats()[1].accent && metronome.Beats()[4].accent,
          "Click timing must reflect BPM, delay, chart/global offsets and measure accents.");
    const auto revision = metronome.CueRevision();
    const auto *cached = metronome.Beats().data();
    accept(metronome.Prepare(skin, document, {1, document.Revision()}, 4, files, 1, hits));
    check(metronome.CueRevision() == revision && cached == metronome.Beats().data(), "Reuse unchanged beat cache.");
    metronome.SetEnabled(true);
    accept(metronome.Prepare(skin, document, {1, document.Revision()}, 4, files, 1, hits));
    check(metronome.CueRevision() != revision && metronome.Cues().size() == metronome.Beats().size() + 1 &&
              hits.size() == 1,
          "Toggle adds playback cues without altering analysis hits.");
    pattern.timing = {{{0, {3, 4}}, TimingDirectiveType::DelayMilliseconds, -750}};
    accept(document.Replace(pattern, {}));
    accept(metronome.Prepare(skin, document, {1, document.Revision()}, 4, files, 1, hits));
    check(metronome.Beats()[0].seconds == .2 && metronome.Beats()[1].seconds == .7 &&
          metronome.Beats()[2].seconds == .95, "Negative delay must remove invaded ticks and advance surviving beats.");
    check(metronome.Beats()[3].seconds == 1.45,
          "Negative delay must remove invaded ticks and advance surviving beats.");
    accept(document.SetMeasureLength(0, Rational{3, 4}));
    accept(metronome.Prepare(skin, document, {1, document.Revision()}, 4, files, 1, hits));
    check(std::ranges::any_of(metronome.Beats(), [](const auto &beat) { return beat.accent && beat.seconds > .2; }),
          "Measure edits must rebuild accents.");
}
