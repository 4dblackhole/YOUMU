#include "App/FileAccess.h"
#include "Utf8/Utf8.h"

std::string FileSystemProblem(const std::error_code &error, const std::filesystem::path &path)
{
    return "File system error " + std::to_string(error.value()) + ": " + utf8::GenericPathToUtf8Lossy(path);
}
