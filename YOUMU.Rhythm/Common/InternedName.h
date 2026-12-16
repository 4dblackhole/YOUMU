#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_set>

class InternedNameTable;

// A sound or bus name that copies as one pointer, so an audio cue made on each key press never allocates.
// A table (InternedNameTable) makes the names and owns their text; a name borrows it, so it must not outlive its
// table. Each owner of cues keeps its own table: a play session for its notes' and free input's cues, the audio
// session for its metronome. Copying, comparing and reading a name never touches the table.
//
// Contract: two names are compared with == only when one table made both. Equal text from two tables compares
// unequal; code that meets names of two owners (the audio router) looks them up by View() text. Debug builds stop at a
// comparison of names from two tables.
class InternedName final
{
  public:
    InternedName() noexcept = default;

    [[nodiscard]] std::string_view View() const noexcept
    {
        return name_ == nullptr ? std::string_view{} : std::string_view{*name_};
    }

    friend bool operator==(const InternedName &left, const InternedName &right) noexcept
    {
        CheckSameTable(left, right);
        return left.name_ == right.name_;
    }
    friend bool operator==(const InternedName &left, const std::string_view right) noexcept
    {
        return left.View() == right;
    }
    friend bool operator==(const InternedName &left, const char *right) noexcept
    {
        return left.View() == std::string_view{right};
    }
    friend bool operator==(const InternedName &left, const std::string &right) noexcept
    {
        return left.View() == right;
    }

  private:
    friend class InternedNameTable;
    InternedName(const std::string *name, [[maybe_unused]] const InternedNameTable *table) noexcept;
    // Debug: stops at a comparison of names from two tables (see the contract above).
    static void CheckSameTable(const InternedName &left, const InternedName &right) noexcept;

    // Null for the empty name; otherwise an entry of the table that made it, which outlives the name.
    // style-allow(raw-pointer-member): domain library: no engine dependency
    const std::string *name_{};
#if defined(_DEBUG)
    // The table that made the name, for CheckSameTable only; null for the empty name.
    // style-allow(raw-pointer-member): identity key: compared only
    const InternedNameTable *table_{};
#endif
};

// Makes names and owns their text until it is destroyed. A node container keeps each text at one address while the
// table grows. One thread at a time: the owner fills it while it builds its cues (a session on a chart worker, then
// handed over whole), and later only reads names. The table neither copies nor moves, so names keep their text.
class InternedNameTable final
{
  public:
    InternedNameTable() = default;
    InternedNameTable(const InternedNameTable &) = delete;
    InternedNameTable &operator=(const InternedNameTable &) = delete;

    // The name with this text, made once per table; the empty text is the empty name.
    [[nodiscard]] InternedName Intern(std::string_view name);

  private:
    struct Hash
    {
        using is_transparent = void;
        [[nodiscard]] std::size_t operator()(const std::string_view name) const noexcept
        {
            return std::hash<std::string_view>{}(name);
        }
    };
    std::unordered_set<std::string, Hash, std::equal_to<>> names_;
};
