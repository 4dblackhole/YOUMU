#pragma once
#include "Judgement/JudgeLevel.h"
#include "Gauge/HpLevel.h"
#include "Model/Submodules/ChartTypes.h"

enum class TimingDirectiveType : std::uint8_t
{
    Bpm,
    MeasureLength,
    DelayMilliseconds,
};

struct TimingDirective
{
    MusicalPosition position;
    TimingDirectiveType type{TimingDirectiveType::Bpm};
    double value{};
    Rational ratio{1, 1};
    SourceLocation source;
};

struct PatternNote
{
    MusicalPosition position;
    int keyType{};
    int actionType{};
    std::string hitSound;
    std::vector<std::string> extraData;
    SourceLocation source;
    std::size_t sourceOrder{};
};

// One chart maker, as the file names them, and their romanized name; empty when not filled in (NotationText).
struct PatternMaker
{
    std::string name;
    std::string romanized;
    [[nodiscard]] bool operator==(const PatternMaker &) const = default;
};

// The YMP format version the game reads and writes (FMT-01.23).
inline constexpr int YmpFormatVersion = 1;

struct PatternDocument
{
    std::filesystem::path sourcePath;
    // The song is not named here: a YMP belongs to the song folder it is stored in (SongLayout).
    std::filesystem::path effectFile;
    // Relative to the song folder's BG folder, independently of the YMP folder.
    std::filesystem::path backgroundFile;
    double backgroundOffsetX{}, backgroundOffsetY{}; // 1280x720 logical space, +Y up.
    // The first maker is the one screens with room for one show.
    std::vector<PatternMaker> makers;
    std::vector<std::string> tags;
    std::string name;
    std::string romanizedName; // Empty when not filled in (NotationText).
    std::string mode;
    double patternOffsetMilliseconds{};
    // Where song select's preview starts and repeats, in milliseconds from the start of the song's audio (not chart
    // time). Empty when the chart names none: the preview then starts at the beginning.
    std::optional<std::int64_t> previewMilliseconds;
    double baseBpm{120.0};
    JudgeLevel judgementLevel;
    HpLevel hpLevel;
    std::vector<TimingDirective> timing;
    std::vector<PatternNote> notes;
    // Each entry is the zero-based measure that starts a new notation
    // system after a `---` boundary in the source YMP.
    std::vector<std::int64_t> systemBreakMeasures;
};
