#include "OsuImportValidation.h"
#include "App/FileAccess.h"
#include "JsonReader.h"
#include "Mode/PlayGameModeFactory.h"
#include "Parsing/ChartParser.h"
#include <Windows.h>
#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace
{
    constexpr std::string_view InvalidResult = "Invalid converter JSON v1 result.";

    struct ConvertedFiles
    {
        std::filesystem::path music, pattern, effects;
        std::optional<std::size_t> sourceObjects, noteRows;
        // Source objects the converter did not create because an earlier one occupies their start (GAME-06).
        // A converter that predates the field skips nothing.
        std::size_t skippedObjects{};
        // Red points slower than 15 BPM, whose tempo is not written. A converter that predates the field refused them.
        std::size_t slowTempoPoints{};
    };

    // Reads only the bundled converter's JSON v1 result: unknown fields are skipped, but the whole document must be
    // valid JSON. Nothing when it is not, or when a required field is missing or wrong.
    std::filesystem::path ConvertedPath(JsonReader &in)
    {
        const auto value = in.String();
        if (value.find('\0') != std::string::npos)
        {
            in.Fail();
            return {};
        }
        return std::filesystem::path(std::u8string_view(reinterpret_cast<const char8_t *>(value.data()), value.size()));
    }
    std::optional<ConvertedFiles> ReadConverterResult(const std::string_view output)
    {
        JsonReader in(output);
        ConvertedFiles result;
        bool version{}, success{}, files{};
        const auto count = [&in] { return static_cast<std::size_t>(in.Unsigned()); };
        in.Object([&](const std::string &key) {
            if (key == "version") version = in.Unsigned() == 1;
            else if (key == "success") { in.Literal("true"); success = true; }
            else if (key == "sourceObjects") result.sourceObjects = count();
            else if (key == "skippedObjects") result.skippedObjects = count();
            else if (key == "slowTempoPoints") result.slowTempoPoints = count();
            else if (key == "noteRows") result.noteRows = count();
            else if (key == "files")
            {
                in.Object([&](const std::string &file) {
                    if (file == "ymm") result.music = ConvertedPath(in);
                    else if (file == "ymp") result.pattern = ConvertedPath(in);
                    else if (file == "yme") result.effects = ConvertedPath(in);
                    else in.Skip();
                });
                files = true;
            }
            else in.Skip();
        });
        in.End();
        if (in.Failed() || !version || !success) return std::nullopt;
        if (!files || !result.sourceObjects || !result.noteRows) return std::nullopt;
        if (result.skippedObjects > *result.sourceObjects) return std::nullopt;
        if (result.music.empty() || result.pattern.empty() || result.effects.empty()) return std::nullopt;
        return result;
    }

    // The converted file under the conversion folder, or why the converter broke its contract.
    std::variant<std::filesystem::path, std::string> ImportedPath(const std::filesystem::path &path,
                                                                  const std::filesystem::path &root)
    {
        std::error_code error;
        const auto file = std::filesystem::canonical(path, error);
        if (error) return FileSystemProblem(error, path);
        auto parent = root.begin(), child = file.begin();
        for (; parent != root.end(); ++parent, ++child)
            if (child == file.end() || CompareStringOrdinal(parent->c_str(), -1, child->c_str(), -1, TRUE) != CSTR_EQUAL)
                return std::string("Converted file is outside the conversion folder.");
        if (!std::filesystem::is_regular_file(file, error)) return std::string("Converted file is missing.");
        return file;
    }
    // The first diagnostic of a converted file or its play session: any of them refuses the chart.
    std::optional<std::string> FirstDiagnostic(const std::vector<Diagnostic> &diagnostics)
    {
        if (diagnostics.empty()) return std::nullopt;
        return diagnostics.front().message;
    }
}

std::variant<ConvertedOsuChart, std::string> ValidateConvertedOsuResult(std::string_view output,
                                                                       const std::filesystem::path &outputFolder)
{
    // Validate the producer result and saved references before constructing any
    // play session. All objects remain local to the import worker.
    const auto files = ReadConverterResult(output);
    if (!files) return std::string(InvalidResult);
    std::error_code error;
    const auto root = std::filesystem::canonical(outputFolder, error);
    if (error) return FileSystemProblem(error, outputFolder);
    ConvertedOsuChart chart;
    const std::array<std::pair<const std::filesystem::path *, std::filesystem::path *>, 3> converted{
        {{&files->music, &chart.musicFile}, {&files->pattern, &chart.patternFile}, {&files->effects, &chart.effectFile}}};
    for (const auto &[from, to] : converted)
    {
        auto imported = ImportedPath(*from, root);
        if (auto *problem = std::get_if<std::string>(&imported)) return std::move(*problem);
        *to = std::get<std::filesystem::path>(std::move(imported));
    }
    const ChartParser parser;
    auto music = parser.ParseMusicFile(chart.musicFile);
    auto pattern = parser.ParsePatternFile(chart.patternFile);
    const auto effects = parser.ParseEffectFile(chart.effectFile);
    const std::array<const std::vector<Diagnostic> *, 3> parsed{&music.diagnostics, &pattern.diagnostics,
                                                                &effects.diagnostics};
    for (const auto *diagnostics : parsed)
        if (auto problem = FirstDiagnostic(*diagnostics)) return std::move(*problem);
    // The audio and the background are still where the osu! file names them; placing the
    // chart into a song folder checks and copies them.
    if (music.document.audioFile.empty())
        return "Converted music metadata names no audio file.";
    const auto referenced = chart.patternFile.parent_path() / pattern.document.effectFile;
    const bool sameEffects = std::filesystem::equivalent(referenced, chart.effectFile, error);
    if (error) return FileSystemProblem(error, referenced);
    if (!sameEffects || pattern.document.notes.size() != *files->noteRows)
        return "Converted file references or note rows do not match the result.";

    // Gameplay compatibility belongs to the Client. A converter success alone
    // does not guarantee the selected mode accepts every source object.
    const auto mode = TryCreatePlayGameMode(pattern.document.mode);
    if (!mode) return "Unsupported game mode: " + pattern.document.mode;
    const auto session = mode->CreateSession(pattern.document, effects.document);
    if (auto problem = FirstDiagnostic(session.diagnostics)) return std::move(*problem);
    if (!session.Succeeded()) return "Converted pattern cannot create a play session.";
    std::size_t notes{};
    for (const auto &lane : session.session->Gear().Lanes()) notes += lane.Notes().size();
    // The converter already left out the objects it skipped; every object it created must play.
    if (notes != *files->sourceObjects - files->skippedObjects) return "YOUMU discarded one or more converted hit objects.";
    chart.music = std::move(music.document);
    chart.pattern = std::move(pattern.document);
    chart.slowTempoPoints = files->slowTempoPoints;
    return chart;
}
