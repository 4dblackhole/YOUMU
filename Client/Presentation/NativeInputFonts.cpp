#include "Presentation/NativeInputFonts.h"
#include "Presentation/UiFonts.h"

#include <Windows.h>

#include <cstddef>
#include <span>

namespace
{
    // A font registered from its bytes in memory while the object lives. AddFontMemResourceEx registrations are
    // private to this process; nothing is installed and no file on disk is read.
    class PrivateMemoryFont final
    {
      public:
        explicit PrivateMemoryFont(const std::span<const std::byte> bytes) noexcept
        {
            if (bytes.empty() || bytes.size() > MAXDWORD)
                return;
            DWORD registeredFaces = 0;
            // GDI only reads the bytes; the parameter is not const for historical reasons.
            handle_ = AddFontMemResourceEx(const_cast<std::byte *>(bytes.data()), static_cast<DWORD>(bytes.size()),
                                           nullptr, &registeredFaces);
        }
        ~PrivateMemoryFont()
        {
            if (handle_ != nullptr)
                RemoveFontMemResourceEx(handle_);
        }
        PrivateMemoryFont(const PrivateMemoryFont &) = delete;
        PrivateMemoryFont &operator=(const PrivateMemoryFont &) = delete;

      private:
        HANDLE handle_{};
    };
} // namespace

std::wstring_view native_input_fonts::Number(const UiFonts &fonts) noexcept
{
    // Kept global on purpose: Windows holds a private font registration for the whole process, so the object that
    // undoes it is process-wide too. Registered on the first number input; removed in static destruction at exit,
    // after the Client and its inputs. It reads the bytes UiFonts borrows from the executable's RCDATA pack, which
    // live until the process ends, so they outlive this registration.
    [[maybe_unused]] static const PrivateMemoryFont font(fonts.NumberMedium().bytes);
    return NumberFamily;
}
