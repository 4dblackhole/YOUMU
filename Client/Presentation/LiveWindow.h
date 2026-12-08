#pragma once
#include "PhantomCore.h"

// The game window's client size, read when it is needed (EngineServices::window) and never copied: a copy taken at
// Initialize is stale after a resolution change. A view borrows it in Initialize and lets it go in Shutdown.
class LiveWindow final
{
  public:
    // window: EngineServices::window, valid from Initialize until Shutdown.
    void Borrow(const PhantomCore::IWindowSize &window) noexcept
    {
        window_ = PhantomCore::Borrowed<const PhantomCore::IWindowSize>(window);
    }
    void Release() noexcept { window_.Reset(); }
    // The client size now; empty before Initialize and after Shutdown.
    [[nodiscard]] PhantomCore::WindowResolution Size() const noexcept
    {
        return window_ != nullptr ? window_->ClientSize() : PhantomCore::WindowResolution{};
    }
    // The same in the float pixels that Canvases and pointer mapping take.
    [[nodiscard]] PhantomCore::Size Pixels() const noexcept
    {
        const PhantomCore::WindowResolution size = Size();
        return {static_cast<float>(size.width), static_cast<float>(size.height)};
    }

  private:
    // EngineServices::window, borrowed from Initialize until Shutdown.
    PhantomCore::Borrowed<const PhantomCore::IWindowSize> window_;
};
