#include "Presentation/NativeInputFonts.h"
#include "Presentation/UiFonts.h"

#include <Windows.h>

#include <string>
#include <utility>

namespace
{
    // A font file registered for this process only (FR_PRIVATE) while the object lives.
    class PrivateFontFile final
    {
      public:
        explicit PrivateFontFile(std::wstring path) noexcept : path_(std::move(path))
        {
            registered_ = !path_.empty() && AddFontResourceExW(path_.c_str(), FR_PRIVATE, nullptr) > 0;
        }
        ~PrivateFontFile()
        {
            if (registered_)
                RemoveFontResourceExW(path_.c_str(), FR_PRIVATE, nullptr);
        }
        PrivateFontFile(const PrivateFontFile &) = delete;
        PrivateFontFile &operator=(const PrivateFontFile &) = delete;

      private:
        std::wstring path_;
        bool registered_{};
    };

    // The same file UiFonts resolved for the game's own number text.
    [[nodiscard]] std::wstring NumberFontFile(const UiFonts &fonts) noexcept
    {
        try
        {
            return fonts.NumberMedium().value;
        }
        catch (...)
        {
            return {};
        }
    }
} // namespace

std::wstring_view native_input_fonts::Number(const UiFonts &fonts) noexcept
{
    // Kept global on purpose: Windows holds a private font registration for the whole process, so the object that
    // undoes it is process-wide too. Registered on the first number input; removed in static destruction at exit,
    // after the Client and its inputs. It copies the path, so it borrows nothing from fonts.
    [[maybe_unused]] static const PrivateFontFile font(NumberFontFile(fonts));
    return NumberFamily;
}
