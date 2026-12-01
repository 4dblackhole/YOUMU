#include "Common/InternedName.h"

#include <cstddef>
#include <functional>
#include <mutex>
#include <unordered_set>

namespace
{
struct NameHash
{
    using is_transparent = void;
    [[nodiscard]] std::size_t operator()(const std::string_view name) const noexcept
    {
        return std::hash<std::string_view>{}(name);
    }
};

// The one owner of every interned name. A node container keeps each string at one address while the set grows.
class NameTable final
{
  public:
    [[nodiscard]] const std::string *Intern(const std::string_view name)
    {
        const std::scoped_lock lock(mutex_);
        const auto found = names_.find(name);
        if (found != names_.end())
            return &*found;
        return &*names_.emplace(name).first;
    }

  private:
    std::mutex mutex_;
    std::unordered_set<std::string, NameHash, std::equal_to<>> names_;
};

[[nodiscard]] NameTable &Names()
{
    static NameTable table;
    return table;
}
} // namespace

InternedName::InternedName(const std::string_view name)
    : name_(name.empty() ? nullptr : Names().Intern(name))
{
}
