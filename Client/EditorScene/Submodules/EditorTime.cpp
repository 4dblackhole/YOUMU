#include "EditorTime.h"
#include "Contract/ContractFailure.h"

void FailEditorTimeContract(const std::string_view what, const std::source_location where) noexcept
{
    FailContract(what, where);
}
