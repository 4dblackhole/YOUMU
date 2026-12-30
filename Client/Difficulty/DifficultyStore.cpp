#include "Difficulty/DifficultyStore.h"
#include "App/FileAccess.h"
#include "App/SqliteAccess.h"
#include "Catalog/ChartHash.h"
#include <array>
#include <cstring>
#include <span>
#include <system_error>
#include <utility>

using namespace sqlite_access;

namespace
{
    // One row per stroke count, its grades in the order of DifficultyGoal: the chart's own value (ChartDifficulty). A
    // build that shows only that value reads these rows, and the file is every installed build's, so they are written
    // with each table. This build reads the tables.
    constexpr const char *CreateDifficulties =
        "CREATE TABLE IF NOT EXISTS Difficulties (Rules TEXT NOT NULL, Chart TEXT NOT NULL, GreatWindow INTEGER NOT "
        "NULL, GoodWindow INTEGER NOT NULL, Strokes INTEGER NOT NULL, Perfect REAL NOT NULL, FullCombo REAL NOT NULL, "
        "Accuracy99 REAL NOT NULL, Accuracy96 REAL NOT NULL, Accuracy90 REAL NOT NULL, Accuracy85 REAL NOT NULL, "
        "PRIMARY KEY (Rules, Chart, GreatWindow, GoodWindow, Strokes)) WITHOUT ROWID";
    constexpr const char *InsertDifficulty =
        "INSERT OR REPLACE INTO Difficulties (Rules, Chart, GreatWindow, GoodWindow, Strokes, Perfect, FullCombo, "
        "Accuracy99, Accuracy96, Accuracy90, Accuracy85) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)";
    // One row per chart: its DifficultyTable (BytesOf).
    constexpr const char *CreateTables =
        "CREATE TABLE IF NOT EXISTS Tables (Rules TEXT NOT NULL, Chart TEXT NOT NULL, GreatWindow INTEGER NOT NULL, "
        "GoodWindow INTEGER NOT NULL, Grades BLOB NOT NULL, PRIMARY KEY (Rules, Chart, GreatWindow, GoodWindow))";
    constexpr const char *SelectTables = "SELECT Chart, GreatWindow, GoodWindow, Grades FROM Tables WHERE Rules=?";
    constexpr const char *SelectTable =
        "SELECT Grades FROM Tables WHERE Rules=? AND Chart=? AND GreatWindow=? AND GoodWindow=?";
    constexpr const char *InsertTable =
        "INSERT OR REPLACE INTO Tables (Rules, Chart, GreatWindow, GoodWindow, Grades) VALUES (?, ?, ?, ?, ?)";
    constexpr int InsertedGrades = 6; // The first grade's parameter.
    static_assert(DifficultyGoalCount == 6, "Add a column for a new goal and raise the schema.");

    // A table as bytes: the plain list and then the buzzing one, way of playing by way of playing and goal by goal. A
    // grade is its three doubles and a byte for how it was reached, twice the mash and one more when it buzzes.
    constexpr std::size_t GradeBytes = 3 * sizeof(double) + 1, StyleBytes = 2 * DifficultyGoalCount * GradeBytes;

    std::vector<std::byte> BytesOf(const DifficultyTable &table)
    {
        std::vector<std::byte> bytes;
        bytes.reserve(table.plain.size() * StyleBytes);
        for (const auto *const list : {&table.plain, &table.buzzing})
            for (const auto &style : *list)
                for (const auto &grade : style)
                {
                    const std::array numbers{grade.physical, grade.reading, grade.total};
                    const auto written = std::as_bytes(std::span(numbers));
                    bytes.insert(bytes.end(), written.begin(), written.end());
                    bytes.push_back(static_cast<std::byte>(grade.way.mash * 2 + (grade.way.buzzes ? 1 : 0)));
                }
        return bytes;
    }
    // Nothing for bytes that are not a table of the ways of playing measured now.
    std::optional<DifficultyTable> TableOf(const std::span<const std::byte> bytes)
    {
        const auto styles = DifficultyRules::Styles().size();
        if (bytes.size() != styles * StyleBytes)
            return std::nullopt;
        DifficultyTable table{std::vector<StyleGrades>(styles), std::vector<StyleGrades>(styles)};
        std::size_t at = 0;
        for (auto *const list : {&table.plain, &table.buzzing})
            for (auto &style : *list)
                for (auto &grade : style)
                {
                    std::array<double, 3> numbers{};
                    std::memcpy(numbers.data(), bytes.data() + at, sizeof(numbers));
                    const auto way = std::to_integer<std::size_t>(bytes[at + sizeof(numbers)]);
                    grade = {numbers[0], numbers[1], numbers[2], {.mash = way / 2, .buzzes = way % 2 != 0}};
                    at += GradeBytes;
                }
        return table;
    }

    // ListedStylesOf the table these bytes are, without making the table; nothing as TableOf.
    std::optional<ListedStyles> ListedStylesIn(const std::span<const std::byte> bytes)
    {
        const auto count = DifficultyRules::Styles().size();
        if (bytes.size() != count * StyleBytes)
            return std::nullopt;
        ListedStyles styles(count);
        // The buzzing list follows the plain one; a grade is its physical, reading and total values.
        constexpr std::size_t TotalAt = 2 * sizeof(double);
        const auto *grade = bytes.data() + count * DifficultyGoalCount * GradeBytes;
        for (auto &style : styles)
            for (std::size_t goal = 0; goal < DifficultyGoalCount; ++goal, grade += GradeBytes)
            {
                std::memcpy(&style.physical[goal], grade, sizeof(double));
                std::memcpy(&style.total[goal], grade + TotalAt, sizeof(double));
            }
        return styles;
    }

    void DeleteDatabase(const std::filesystem::path &path, Failure &failure)
    {
        // The files beside it go first, so no journal stays behind for the new database.
        for (std::size_t i = DatabaseFileSuffixes.size(); i-- > 0;)
        {
            auto file = path;
            file += DatabaseFileSuffixes[i];
            std::error_code error;
            std::filesystem::remove(file, error);
            if (error)
                failure.Set(FileSystemProblem(error, file));
        }
    }

    // The open database at the current schema; null after a failure.
    Database OpenCurrent(const std::filesystem::path &path, Failure &failure)
    {
        auto db = Connect(path, failure);
        const int schema = SchemaOf(db.get(), failure);
        if (schema > DifficultyStore::SchemaVersion)
            failure.Set("The difficulty database is of a newer version.");
        if (schema == 0 && !failure.Failed())
        {
            Transaction transaction(db.get(), failure);
            Execute(db.get(), CreateDifficulties, failure);
            Execute(db.get(), CreateTables, failure);
            SetSchema(db.get(), DifficultyStore::SchemaVersion, failure);
            transaction.Commit();
        }
        if (failure.Failed())
            db.reset();
        return db;
    }

    // Runs `work` on the open database; on a damaged one or one of an older schema, on a new database in its place.
    template <class Work> void WithDatabase(const std::filesystem::path &path, Failure &failure, const Work work)
    {
        bool old = false;
        {
            const auto db = OpenCurrent(path, failure);
            old = !failure.Failed() && SchemaOf(db.get(), failure) < DifficultyStore::SchemaVersion;
            if (!failure.Failed() && !old)
                work(db.get());
        }
        if (!old && !failure.Damaged())
            return;
        static_cast<void>(failure.Take());
        DeleteDatabase(path, failure);
        const auto db = OpenCurrent(path, failure);
        if (!failure.Failed())
            work(db.get());
    }

    std::vector<StoredDifficulty> ReadAll(sqlite3 *db, const std::string &rules, Failure &failure)
    {
        std::vector<StoredDifficulty> values;
        const auto statement = Prepare(db, SelectTables, failure);
        Text(db, statement.get(), 1, rules, failure);
        int status = SQLITE_DONE;
        while (!failure.Failed() && (status = sqlite3_step(statement.get())) == SQLITE_ROW)
        {
            auto *const row = statement.get();
            auto styles = ListedStylesIn(ReadBlob(row, 3));
            if (!styles)
                continue;
            const DifficultyWindows windows{RhythmDuration{sqlite3_column_int64(row, 1)},
                                            RhythmDuration{sqlite3_column_int64(row, 2)}};
            values.push_back({{ReadText(row, 0), windows}, std::move(*styles)});
        }
        if (!failure.Failed())
            failure.Check(db, status);
        return values;
    }

    // Binds the first four parameters of a statement about one chart of these rules.
    void BindKey(sqlite3 *db, sqlite3_stmt *statement, const std::string &rules, const DifficultyKey &key,
                 Failure &failure)
    {
        Text(db, statement, 1, rules, failure);
        Text(db, statement, 2, key.chartHash, failure);
        Integer(db, statement, 3, key.windows.great.count(), failure);
        Integer(db, statement, 4, key.windows.good.count(), failure);
    }

    std::optional<DifficultyTable> ReadTable(sqlite3 *db, const std::string &rules, const DifficultyKey &key,
                                             Failure &failure)
    {
        const auto statement = Prepare(db, SelectTable, failure);
        BindKey(db, statement.get(), rules, key, failure);
        const int status = failure.Failed() ? SQLITE_DONE : sqlite3_step(statement.get());
        if (status == SQLITE_ROW)
            return TableOf(ReadBlob(statement.get(), 0));
        if (!failure.Failed())
            failure.Check(db, status);
        return std::nullopt;
    }

    void WriteTables(sqlite3 *db, const std::string &rules, const std::vector<DifficultyRecord> &records,
                     Failure &failure)
    {
        const auto statement = Prepare(db, InsertTable, failure);
        for (const auto &record : records)
        {
            if (!failure.Failed())
                failure.Check(db, sqlite3_reset(statement.get()));
            BindKey(db, statement.get(), rules, record.key, failure);
            Blob(db, statement.get(), 5, BytesOf(record.values.table), failure);
            Step(db, statement.get(), failure);
        }
    }

    void WriteAll(sqlite3 *db, const std::string &rules, const std::vector<DifficultyRecord> &records, Failure &failure)
    {
        Transaction transaction(db, failure);
        WriteTables(db, rules, records, failure);
        const auto statement = Prepare(db, InsertDifficulty, failure);
        for (const auto &[key, values] : records)
            for (std::size_t strokes = 0; strokes < DifficultyStrokesCount; ++strokes)
            {
                if (!failure.Failed())
                    failure.Check(db, sqlite3_reset(statement.get()));
                BindKey(db, statement.get(), rules, key, failure);
                Integer(db, statement.get(), 5, static_cast<std::int64_t>(strokes), failure);
                for (std::size_t goal = 0; goal < DifficultyGoalCount; ++goal)
                    Real(db, statement.get(), InsertedGrades + static_cast<int>(goal),
                         values.difficulty.grades[strokes][goal], failure);
                Step(db, statement.get(), failure);
            }
        transaction.Commit();
    }
} // namespace

DifficultyStore::DifficultyStore(std::filesystem::path database, const std::string &rules)
    : path_(std::move(database)), rules_(ChartBytesHash(rules).value_or(rules))
{
}

std::variant<std::vector<StoredDifficulty>, std::string> DifficultyStore::Load() const
{
    std::error_code error;
    if (!std::filesystem::exists(path_, error))
        return error ? std::variant<std::vector<StoredDifficulty>, std::string>{FileSystemProblem(error, path_)}
                     : std::vector<StoredDifficulty>{};
    Failure failure;
    std::vector<StoredDifficulty> values;
    WithDatabase(path_, failure, [&](sqlite3 *db) { values = ReadAll(db, rules_, failure); });
    if (auto problem = failure.Take())
        return std::move(*problem);
    return values;
}

std::variant<std::optional<DifficultyTable>, std::string> DifficultyStore::LoadTable(const DifficultyKey &key) const
{
    using Answer = std::variant<std::optional<DifficultyTable>, std::string>;
    std::error_code error;
    if (!std::filesystem::exists(path_, error))
        return error ? Answer{FileSystemProblem(error, path_)} : Answer{std::nullopt};
    Failure failure;
    std::optional<DifficultyTable> table;
    WithDatabase(path_, failure, [&](sqlite3 *db) { table = ReadTable(db, rules_, key, failure); });
    if (auto problem = failure.Take())
        return std::move(*problem);
    return table;
}

std::optional<std::string> DifficultyStore::Save(const std::vector<DifficultyRecord> &records) const
{
    Failure failure;
    WithDatabase(path_, failure, [&](sqlite3 *db) { WriteAll(db, rules_, records, failure); });
    return failure.Take();
}
