#pragma once
#include "Catalog/SongCatalog.h"
#include "Judgement/AccuracyRange.h"
#include "Lane/Lane.h"
#include "Mode/PlayGameMode.h"
#include "Note/Submodules/RuleBasedNote.h"
#include "Note/Submodules/TapInputRule.h"
#include "Parsing/ChartParser.h"
#include "Taiko/TaikoMode.h"
#include "Time/RhythmTimer.h"
#include "Timing/MusicalTimeline.h"
#include "Editing/ChartEditor.h"
#include "Audio/EditorAudioAnalysis.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace tests
{

    [[nodiscard]] inline std::unique_ptr<INote> MakeTap(
        NoteId id, RhythmTime time,
        const std::shared_ptr<const AccuracyRange> &profile)
    {
        return std::make_unique<RuleBasedNote>(id, time, *profile,
                                                       std::make_unique<TapInputRule>(1));
    }

    inline void Require(const bool condition, const std::string &message)
    {
        if (!condition)
        {
            throw std::runtime_error(message);
        }
    }

    // Everything an analysis holds, value for value; the room its buffers have reserved is not compared.
    inline void RequireSameAnalysis(const AudioAnalysis &actual, const AudioAnalysis &expected,
                                    const std::string &message)
    {
        Require(actual.sampleRate == expected.sampleRate && actual.durationSeconds == expected.durationSeconds,
                message);
        const auto sameFrame = [](const SpectrumFrame &a, const SpectrumFrame &b) {
            const bool extrema = a.minimum == b.minimum && a.maximum == b.maximum;
            return extrema && a.peak == b.peak && a.bands == b.bands;
        };
        Require(std::ranges::equal(actual.frames, expected.frames, sameFrame), message);
        Require(actual.pcm && expected.pcm && actual.pcm->samples == expected.pcm->samples, message);
        const auto samePeak = [](const WaveformPeak &a, const WaveformPeak &b) {
            return a.minimum == b.minimum && a.maximum == b.maximum;
        };
        const auto sameLevel = [&](const auto &a, const auto &b) { return std::ranges::equal(a, b, samePeak); };
        Require(std::ranges::equal(actual.pcm->waveform, expected.pcm->waveform, sameLevel), message);
    }

    // ChartEditor returns a rejected edit as an EditError. These read it back as the exception the checks
    // catch: std::invalid_argument for an edit, std::runtime_error for a refused save.
    inline void RequireEdit(std::optional<EditError> error)
    {
        if (error)
            throw std::invalid_argument(error->message);
    }
    inline void RequireSaved(std::optional<EditError> error)
    {
        if (error)
            throw std::runtime_error(error->message);
    }

    // The editor's range queries fill a caller's buffer; the checks read a fresh one.
    [[nodiscard]] inline std::vector<const CompiledPatternNote *> NotesInMeasures(const IEditorDocument &document,
                                                                                std::int64_t begin, std::int64_t end)
    {
        std::vector<const CompiledPatternNote *> notes;
        document.NotesInMeasures(begin, end, notes);
        return notes;
    }
    [[nodiscard]] inline std::vector<const CompiledPatternNote *> NotesInTimeRange(const IEditorDocument &document,
                                                                                 RhythmTime begin, RhythmTime end)
    {
        std::vector<const CompiledPatternNote *> notes;
        document.NotesInTimeRange(begin, end, notes);
        return notes;
    }

    class TemporaryDirectory final
    {
      public:
        explicit TemporaryDirectory(std::string_view name)
        {
            const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
            path_ = std::filesystem::temp_directory_path() /
                    (std::string(name) + "-" + std::to_string(nonce));
            std::filesystem::create_directories(path_);
        }

        ~TemporaryDirectory()
        {
            std::error_code ignored;
            std::filesystem::remove_all(path_, ignored);
        }

        [[nodiscard]] const std::filesystem::path &Path() const noexcept
        {
            return path_;
        }

      private:
        std::filesystem::path path_;
    };

    inline void WriteTextFile(const std::filesystem::path &path, const std::string_view contents)
    {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream stream(path, std::ios::binary);
        if (!stream)
        {
            throw std::runtime_error("Failed to create a temporary chart file.");
        }
        stream.write(contents.data(), static_cast<std::streamsize>(contents.size()));
    }

    [[nodiscard]] inline bool HasEvent(const NoteProcessResult &result,
                                       const NoteEventType type)
    {
        return std::ranges::any_of(
            result.events, [type](const NoteEvent &event) { return event.type == type; });
    }

    [[nodiscard]] inline PatternDocument MakeLongPattern(
        const TaikoNoteType type, std::vector<std::string> extraData = {})
    {
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 120.0;
        pattern.judgementLevel = 50;
        pattern.notes.push_back(PatternNote{
            .position = {0, Rational{0, 1}},
            .keyType = static_cast<int>(type),
            .actionType = static_cast<int>(TaikoPatternAction::LongNoteStart),
            .extraData = std::move(extraData),
            .sourceOrder = 0});
        pattern.notes.push_back(PatternNote{
            .position = {0, Rational{1, 2}},
            .keyType = static_cast<int>(type),
            .actionType = static_cast<int>(TaikoPatternAction::LongNoteEnd),
            .sourceOrder = 1});
        return pattern;
    }
} // namespace tests
