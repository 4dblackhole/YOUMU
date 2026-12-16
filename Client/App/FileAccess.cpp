#include "App/FileAccess.h"
#include "Utf8/Utf8.h"
#include <fstream>
#include <iterator>

std::string FileSystemProblem(const std::error_code &error, const std::filesystem::path &path)
{
    return "File system error " + std::to_string(error.value()) + ": " + utf8::GenericPathToUtf8Lossy(path);
}

std::optional<std::string> ReadWholeFile(const std::filesystem::path &path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return std::nullopt;
    std::string bytes{std::istreambuf_iterator<char>{file}, {}};
    if (file.bad())
        return std::nullopt;
    return bytes;
}
