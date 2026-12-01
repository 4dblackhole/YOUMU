#pragma once
#include <string>

// Why a chart document or an edit to it was rejected, in the words the editor shows. A rejected edit leaves the
// document as it was. Users make these mistakes while editing (an overlapping note, a curve that is not
// defined), so the checks return this value; the loaders and throwing wrappers turn it into an exception.
struct EditError
{
    std::string message;
};
