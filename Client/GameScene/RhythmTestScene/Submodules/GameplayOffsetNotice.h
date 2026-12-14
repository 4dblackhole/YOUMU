#pragma once

#include "PhantomCore.h"
#include "Presentation/NoticeFade.h"
#include "Presentation/UiFonts.h"

#include <cstdint>
#include <string>

// A short notice at the top of the play and loading screens after the local offset changes
// (osu!-style "Local offset"). It owns a Canvas above the screen fade, created on first use,
// stays for a moment and then fades out. Display only; the controller owns the value.
class GameplayOffsetNotice final
{
  public:
    static constexpr std::uint32_t CanvasOrder = 13; // Above the screen fade (12).

    // fonts: the game client's, which outlives every Scene and the notices they own.
    GameplayOffsetNotice(PhantomCore::ScreenVisual2DManager &visuals, const UiFonts &fonts)
        : visuals_(visuals), fonts_(fonts)
    {
    }
    ~GameplayOffsetNotice()
    {
        Shutdown();
    }
    GameplayOffsetNotice(const GameplayOffsetNotice &) = delete;
    GameplayOffsetNotice &operator=(const GameplayOffsetNotice &) = delete;

    void Show(std::wstring text, std::uint32_t width, std::uint32_t height);
    void Update(double deltaSeconds);
    void OnResize(std::uint32_t width, std::uint32_t height);
    void Shutdown() noexcept;

  private:
    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    PhantomCore::Borrowed<const UiFonts> fonts_;
    PhantomCore::ScreenCanvasHandle handle_;
    // handle_'s Canvas owns these; Shutdown forgets them before releasing it.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> plate_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> label_;
    static constexpr double HoldSeconds = 1.5, FadeSeconds = 0.3;
    NoticeFade fade_{HoldSeconds, FadeSeconds};
};
