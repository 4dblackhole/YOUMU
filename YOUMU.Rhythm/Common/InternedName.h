#pragma once

#include <string>
#include <string_view>

// A sound or bus name that copies as one pointer, so an audio cue made on each key press never allocates.
// Equal names share one entry of a process-wide table. The table alone owns every name and keeps it until the
// process ends, so a name never dangles however long a cue that borrows it lives. Making a name from text
// locks the table; copying, comparing and reading a name do not.
class InternedName final
{
  public:
    InternedName() noexcept = default;
    // Implicit so a cue can still be written with its name as text.
    InternedName(std::string_view name);
    InternedName(const char *name) : InternedName(std::string_view{name}) {}
    InternedName(const std::string &name) : InternedName(std::string_view{name}) {}

    [[nodiscard]] std::string_view View() const noexcept
    {
        return name_ == nullptr ? std::string_view{} : std::string_view{*name_};
    }

    friend bool operator==(const InternedName &left, const InternedName &right) noexcept
    {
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
    // Null for the empty name; otherwise an entry of the table, which outlives every InternedName.
    // style-allow(raw-pointer-member): domain library: no engine dependency
    const std::string *name_{};
};
