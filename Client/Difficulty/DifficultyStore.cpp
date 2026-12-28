#include "Difficulty/DifficultyStore.h"
#include "App/FileAccess.h"
#include "App/SqliteAccess.h"
#include "Catalog/ChartHash.h"
#include <system_error>
#include <utility>

using namespace sqlite_access;

namespace
{
    // One row per stroke count, its grades in the order of DifficultyGoal.
    constexpr const char *CreateDifficulties =
        "CREATE TABLE IF NOT EXISTS Difficulties (Rules TEXT NOT NULL, Chart TEXT NOT NULL, GreatWindow INTEGER NOT "
        "NULL, GoodWindow INTEGER NOT NULL, Strokes INTEGER NOT NULL, Perfect REAL NOT NULL, FullCombo REAL NOT NULL, "
        "Accuracy99 REAL NOT NULL, Accuracy96 REAL NOT NULL, Accuracy90 REAL NOT NULL, Accuracy85 REAL NOT NULL, "
        "PRIMARY KEY (Rules, Chart, GreatWindow, GoodWindow, Strokes)) WITHOUT ROWID";
    constexpr const char *SelectDifficulties =
        "SELECT Chart, GreatWindow, GoodWindow, Strokes, Perfect, FullCombo, Accuracy99, Accuracy96, Accuracy90, "
        "Accuracy85 FROM Difficulties WHERE Rules=? ORDER BY Chart, GreatWindow, GoodWindow, Strokes";
    constexpr const char *InsertDifficulty =
        "INSERT OR REPLACE INTO Difficulties (Rules, Chart, GreatWindow, GoodWindow, Strokes, Perfect, FullCombo, "
        "Accuracy99, Accuracy96, Accuracy90, Accuracy85) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)";
    constexpr int SelectedGrades = 4, InsertedGrades = 6; // The first grade's column and parameter.
    static_assert(DifficultyGoalCount == 6, "Add a column for a new goal and raise the schema.");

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
        const auto statement = Prepare(db, SelectDifficulties, failure);
        Text(db, statement.get(), 1, rules, failure);
        std::size_t rows = 0; // Of the chart being read: a chart counts with a row for every stroke count.
        int status = SQLITE_DONE;
        while (!failure.Failed() && (status = sqlite3_step(statement.get())) == SQLITE_ROW)
        {
            auto *const row = statement.get();
            DifficultyKey key{ReadText(row, 0),
                              {RhythmDuration{sqlite3_column_int64(row, 1)}, RhythmDuration{sqlite3_column_int64(row, 2)}}};
            if (values.empty() || values.back().key != key)
            {
                if (!values.empty() && rows != DifficultyStrokesCount)
                    values.pop_back();
                values.push_back({std::move(key), {}});
                rows = 0;
            }
            const auto strokes = sqlite3_column_int64(row, 3);
            if (strokes < 0 || strokes >= static_cast<std::int64_t>(DifficultyStrokesCount))
                continue;
            ++rows;
            auto &grades = values.back().difficulty.grades[static_cast<std::size_t>(strokes)];
            for (std::size_t goal = 0; goal < DifficultyGoalCount; ++goal)
                grades[goal] = sqlite3_column_double(row, SelectedGrades + static_cast<int>(goal));
        }
        if (!values.empty() && rows != DifficultyStrokesCount)
            values.pop_back();
        if (!failure.Failed())
            failure.Check(db, status);
        return values;
    }

    void WriteAll(sqlite3 *db, const std::string &rules, const std::vector<StoredDifficulty> &values, Failure &failure)
    {
        Transaction transaction(db, failure);
        const auto statement = Prepare(db, InsertDifficulty, failure);
        for (const auto &[key, difficulty] : values)
            for (std::size_t strokes = 0; strokes < DifficultyStrokesCount; ++strokes)
            {
                if (!failure.Failed())
                    failure.Check(db, sqlite3_reset(statement.get()));
                Text(db, statement.get(), 1, rules, failure);
                Text(db, statement.get(), 2, key.chartHash, failure);
                Integer(db, statement.get(), 3, key.windows.great.count(), failure);
                Integer(db, statement.get(), 4, key.windows.good.count(), failure);
                Integer(db, statement.get(), 5, static_cast<std::int64_t>(strokes), failure);
                for (std::size_t goal = 0; goal < DifficultyGoalCount; ++goal)
                    Real(db, statement.get(), InsertedGrades + static_cast<int>(goal), difficulty.grades[strokes][goal],
                         failure);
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

std::optional<std::string> DifficultyStore::Save(const std::vector<StoredDifficulty> &values) const
{
    Failure failure;
    WithDatabase(path_, failure, [&](sqlite3 *db) { WriteAll(db, rules_, values, failure); });
    return failure.Take();
}
