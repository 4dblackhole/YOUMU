#include "Common/InternedName.h"

#include <cassert>

void InternedName::CheckSameTable([[maybe_unused]] const InternedName &left,
                                  [[maybe_unused]] const InternedName &right) noexcept
{
#if defined(_DEBUG)
    const bool twoEntries = left.name_.data() != right.name_.data();
    assert((!twoEntries || left.name_ != right.name_) && "InternedName: names of two tables compared with ==");
#endif
}

InternedName InternedNameTable::Intern(const std::string_view name)
{
    if (name.empty())
        return {};
    auto found = names_.find(name);
    if (found == names_.end())
        found = names_.emplace(name).first;
    return InternedName{*found};
}
