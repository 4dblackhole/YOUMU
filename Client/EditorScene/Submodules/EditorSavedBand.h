#pragma once
#include "PhantomCore.h"
#include "Presentation/NoticeFade.h"
#include "Presentation/UiTheme.h"
#include <string>

// What a save says (osu!'s editor does it like this): a dark band across the middle of the screen with "Saved" and the
// file's name, which fades out after a moment by itself. Display only: it takes no pointer, so what lies under it keeps
// its presses. A component of the band's own node, so it runs on the Canvas's clock and the node is made once.
class EditorSavedBand final : public PhantomCore::Visual2DComponent
{
  public:
    // The hidden band under frame (the editor's centred node), whose Canvas owns it. theme: the game client's or a
    // test's, which outlives the Canvas.
    [[nodiscard]] static EditorSavedBand &Create(PhantomCore::Visual2DNode &frame, const UiTheme &theme);
    explicit EditorSavedBand(const UiTheme &theme) noexcept;

    // Across a frame this wide.
    void Resize(float frameWidth);
    // Shows the band from the start, also while an earlier one still shows.
    void Show(std::wstring title, std::wstring fileName);
    void Update(double elapsedSeconds) override;

  private:
    void Place();
    void Paint();

    PhantomCore::Borrowed<const UiTheme> theme_;
    NoticeFade fade_;
    float width_{};
    // The whole name; a narrow frame shows it cut.
    std::wstring fileName_;

  public:
    // Lends this object to PhantomCore::Borrowed; no Borrowed may still point at it when it goes.
    [[nodiscard]] const PhantomCore::BorrowAnchor &Borrows() const noexcept { return borrows_; }

  private:
    // The anchor: last member, so it is checked first when this object goes.
    [[msvc::no_unique_address]] PhantomCore::BorrowAnchor borrows_;
};
