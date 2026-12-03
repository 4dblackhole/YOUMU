#pragma once
#include "SongSelectUi.h"
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

// The search field above the song list: a Windows text box over a drawn field, and the count of listed songs.
// It reports the text the user typed; the song select changes the search. The Canvas owns the nodes.
class SongSearchBar final
{
  public:
    // window: makes the text box; without one (tests) only the field is drawn. text: the search to begin with.
    SongSearchBar(PhantomCore::Visual2DNode &browser, const SongSelectUi &ui, PhantomCore::IWindowControl *window,
                  const std::wstring &text);
    [[nodiscard]] bool IsClick(const PhantomCore::Action &action) const noexcept;
    [[nodiscard]] bool HasFocus() const noexcept { return focused_; }
    void Focus(bool selectAll);
    void Blur();
    // The text box's text when the user changed it, once. Also follows the box's own focus.
    [[nodiscard]] std::optional<std::wstring> TakeText();
    // Enter or Esc while the field has the keyboard.
    [[nodiscard]] bool LeaveRequested(const PhantomCore::InputState &input);
    // A covered field hides its text box, which would float above what covers it.
    void SetAvailable(bool available);
    // text: the search in use, shown unless the user is typing. songs: how many songs are listed.
    void Show(const std::wstring &text, std::size_t songs);
    void RefreshTexts();
    // Places the text box over the field in window pixels.
    void LayoutInput(const PhantomCore::Visual2DCanvas &canvas, std::uint32_t windowHeight);

  private:
    const SongSelectUi ui_;
    PhantomCore::Visual2DNode &field_;
    PhantomCore::Visual2DNode &countLabel_;
    std::unique_ptr<PhantomCore::ITextInput> input_;
    bool focused_{};
};
