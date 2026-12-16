#include "Common/InternedName.h"

#include <cassert>

InternedName::InternedName(const std::string *const name,
                           [[maybe_unused]] const InternedNameTable *const table) noexcept
    : name_(name)
#if defined(_DEBUG)
      ,
      table_(table)
#endif
{
}

void InternedName::CheckSameTable([[maybe_unused]] const InternedName &left,
                                  [[maybe_unused]] const InternedName &right) noexcept
{
#if defined(_DEBUG)
    const bool named = left.table_ != nullptr && right.table_ != nullptr;
    assert((!named || left.table_ == right.table_) && "InternedName: names of two tables compared with ==");
#endif
}

InternedName InternedNameTable::Intern(const std::string_view name)
{
    if (name.empty())
        return {};
    auto found = names_.find(name);
    if (found == names_.end())
        found = names_.emplace(name).first;
    return {&*found, this};
}
