#pragma once

// A window's text input host that does nothing, for tests whose fields take the keyboard without a window.

#include "PhantomCore.h"

#include <optional>
#include <string>
#include <string_view>

class QuietTextHost final : public PhantomCore::ITextInputHost
{
  public:
    void Activate() noexcept override {}
    void Deactivate() noexcept override {}
    void CancelComposition() noexcept override {}
    void SetCompositionArea(PhantomCore::TextInputArea) noexcept override {}
    std::optional<std::wstring> ReadClipboardText() override { return std::nullopt; }
    bool WriteClipboardText(std::wstring_view) noexcept override { return true; }
    std::optional<double> CaretBlinkSeconds() const noexcept override { return std::nullopt; }
    PhantomCore::DoubleClickSettings DoubleClick() const noexcept override { return {}; }
};
