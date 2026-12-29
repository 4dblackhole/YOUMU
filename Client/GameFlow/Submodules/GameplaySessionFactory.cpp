#include "GameplaySessionFactory.h"
#include "Mode/ChartLoading.h"
#include "Mode/PlayGameModeFactory.h"
#include "Taiko/TaikoMode.h"
#include "Contract/ContractFailure.h"
#include "Utf8/Utf8.h"
namespace
{
    void AddPatternNote(PatternDocument &pattern, const std::int64_t measure,
                        const std::int64_t numerator, const std::int64_t denominator,
                        const TaikoNoteType type, const TaikoPatternAction action,
                        std::vector<std::string> extraData = {})
    {
        PatternNote note;
        note.position =
            MusicalPosition{measure, Rational{numerator, denominator}};
        note.keyType = static_cast<int>(type);
        note.actionType = static_cast<int>(action);
        note.extraData = std::move(extraData);
        note.sourceOrder = pattern.notes.size();
        pattern.notes.push_back(std::move(note));
    }

    // The chart's file name, as the error line names it.
    std::string FileName(const std::filesystem::path &chart)
    {
        return utf8::PathToUtf8Lossy(chart.filename());
    }

    GameplaySessionFactory::Result TakeLoadedSession(ModeLoadResult loaded, const GameplayLaunchRequest &request)
    {
        if (loaded.Succeeded())
            return std::move(loaded.session);
        return ChartOpenError{FileName(request.patternPath), loaded.Problem()};
    }
} // namespace

GameplaySessionFactory::Result GameplaySessionFactory::Create(const GameplayLaunchRequest &request, bool debugMode)
{
    if (!request.IsValid())
    {
        return debugMode ? CreateLongNoteDebugSession() : CreateDemoSession();
    }
    const auto mode =
        TryCreatePlayGameMode(request.mode, {request.CompiledOffset(), request.inputKeys, request.playOptions});
    if (!mode)
        return ChartOpenError{FileName(request.patternPath), "Unsupported game mode: " + request.mode};
    const OsuChartReader osuCharts;
    return TakeLoadedSession(LoadChartSession(*mode, request.patternPath, request.effectPath, &osuCharts), request);
}

std::optional<GameplaySessionFactory::Result> GameplaySessionFactory::Poll(const GameplayLaunchRequest &request)
{
    if (!loader_.Busy())
        loader_.Start(request);
    auto loaded = loader_.Poll();
    if (!loaded)
        return std::nullopt;
    if (auto *const problem = std::get_if<std::string>(&*loaded))
        return ChartOpenError{FileName(request.patternPath), std::move(*problem)};
    // A player's: the controller's own request never asks for Auto.
    return std::get<std::unique_ptr<PlaySession>>(std::get<PreparedPlay>(std::move(*loaded)));
}

std::unique_ptr<PlaySession> GameplaySessionFactory::CreateDemoSession()
{
    PatternDocument pattern;
    pattern.name = "Architecture test";
    pattern.mode = "Taiko";
    pattern.baseBpm = 120.0;
    pattern.judgementLevel = 50;

    using NoteType = TaikoNoteType;
    using Action = TaikoPatternAction;
    AddPatternNote(pattern, 0, 0, 1, NoteType::Don, Action::Down);
    AddPatternNote(pattern, 0, 1, 4, NoteType::Kat, Action::Down);
    AddPatternNote(pattern, 0, 2, 4, NoteType::BigDon, Action::Down);
    AddPatternNote(pattern, 0, 3, 4, NoteType::BigKat, Action::Down);
    AddPatternNote(pattern, 1, 0, 1, NoteType::Roll, Action::LongNoteStart);
    AddPatternNote(pattern, 2, 0, 1, NoteType::Roll, Action::LongNoteEnd);
    AddPatternNote(pattern, 2, 1, 4, NoteType::TickRoll, Action::LongNoteStart);
    AddPatternNote(pattern, 3, 0, 1, NoteType::TickRoll, Action::LongNoteEnd);

    const TaikoMode mode;
    ModeLoadResult result = mode.CreateSession(pattern);
    if (!result.Succeeded())
    {
        FailContract("Failed to create the Taiko demo session.");
    }
    return std::move(result.session);
}

std::unique_ptr<PlaySession> GameplaySessionFactory::CreateLongNoteDebugSession()
{
    PatternDocument pattern;
    pattern.name = "Long Notes Debug";
    pattern.mode = "Taiko";
    pattern.baseBpm = 180.0;
    pattern.patternOffsetMilliseconds = 104.0;
    pattern.judgementLevel = 50;

    using NoteType = TaikoNoteType;
    using Action = TaikoPatternAction;
    const auto addLong = [&pattern](const std::int64_t measure, const std::int64_t startNumerator, const NoteType type,
                                    std::vector<std::string> extraData = {})
    {
        AddPatternNote(pattern, measure, startNumerator, 4, type, Action::LongNoteStart, std::move(extraData));
        AddPatternNote(pattern, measure, startNumerator + 1, 4, type, Action::LongNoteEnd);
    };

    addLong(0, 0, NoteType::Roll);
    addLong(0, 2, NoteType::BigRoll);
    addLong(1, 0, NoteType::TickRoll, {"TickDivision=16"});
    addLong(1, 2, NoteType::BigTickRoll, {"TickDivision=16"});
    addLong(2, 0, NoteType::Balloon, {"8"});
    addLong(2, 2, NoteType::DengDeng, {"HitCount=8"});
    addLong(3, 0, NoteType::Buzz, {"Action=Don", "TickDivision=16"});
    addLong(3, 2, NoteType::Buzz, {"Action=Kat", "TickDivision=16"});

    const TaikoMode mode;
    ModeLoadResult result = mode.CreateSession(pattern);
    if (!result.Succeeded())
    {
        FailContract("Failed to create the built-in long-note debug session.");
    }
    return std::move(result.session);
}

void GameplaySessionFactory::PrepareDebugLaunchRequest(GameplayLaunchRequest &request, bool debugMode)
{
    if (!debugMode || request.IsValid())
    {
        return;
    }
    // RhythmTestScene fills an empty songsRoot with the default Songs folder before the request gets here.
    const std::filesystem::path &songs = request.songsRoot;
    const std::filesystem::path patternPath =
        songs / L"Takahashi yoko - Angel Dream Handshaking\\Chart\\Unknown - Long Notes Debug\\"
                L"angeldream [long notes test].ymp";
    const std::filesystem::path musicPath =
        songs / L"Takahashi yoko - Angel Dream Handshaking\\Music\\angel dream hand shaking.mp3";
    if (!std::filesystem::is_regular_file(patternPath))
    {
        return;
    }
    request.patternPath = patternPath;
    if (std::filesystem::is_regular_file(musicPath))
        request.musicPath = musicPath;
    request.mode = "Taiko";
}
