#pragma once
#include "SongSelectUi.h"
#include <cstddef>
#include <optional>
#include <string>

// The search field above the song list: an engine text field on the drawn plate, and the count of listed songs.
// The field is a search box (the caret stays at the end; Enter, Escape and the arrows stay the screen's).
// It reports the text the user typed; the song select changes the search and moves the keyboard focus.
// The Canvas owns the nodes.
class SongSearchBar final
{
  public:
    // text: the search to begin with.
    SongSearchBar(PhantomCore::Visual2DNode &browser, const SongSelectUi &ui, const std::wstring &text);
    [[nodiscard]] PhantomCore::NodeId InputId() const noexcept { return input_->Id(); }
    [[nodiscard]] PhantomCore::TextFieldComponent &Input();
    [[nodiscard]] const PhantomCore::TextFieldComponent &Input() const;
    // The field's text when it differs from the text last taken or shown, once.
    [[nodiscard]] std::optional<std::wstring> TakeText();
    // text: the search in use, shown unless the user is typing. songs: how many songs are listed.
    void Show(const std::wstring &text, std::size_t songs);
    // Empties the field, as if the user had deleted the search; TakeText reports it.
    void Clear();

  private:
    const SongSelectUi ui_;
    PhantomCore::ImageLease magnifier_; // The magnifier's image (see MusicSelectView::Parts).
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> field_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> countLabel_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> input_;
    // The text the song select last knew of: taken from the field or shown in it.
    std::wstring reported_;
};
