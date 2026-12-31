#pragma once
#include "PhantomCore.h"
#include "App/SkinSetSelection.h"
#include "Presentation/ScreenImageRead.h"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// A dark box that shows the pictures of a skin place one after another, each whole and as large as the box takes it at
// its own ratio. Which one is due comes from outside, so boxes side by side show the same element at the same time.
// It holds the picture it shows and the one that comes next, no more; the renderer's worker reads them, and a picture
// that is late leaves the one before it standing until it is there.
class SkinPreviewCell final
{
  public:
    static constexpr double FadeSeconds = .3;

    // Without visuals (tests) the box stays empty. skin: the game client's, as visuals and the parent's Canvas it
    // outlives the cell.
    SkinPreviewCell(PhantomCore::ScreenVisual2DManager *visuals, const SkinSetSelection &skin,
                    PhantomCore::Visual2DNode &parent, PhantomCore::Rect bounds, std::string name);

    // The pictures of the place, one for each step. The same ones as before change nothing.
    void Show(std::vector<std::filesystem::path> pictures);
    // Shows nothing and lets go of its images.
    void Clear() noexcept;
    // step: which picture is due; the next one is read ahead. pixelScale: screen pixels per unit of the box.
    void Update(std::size_t step, double elapsedSeconds, float pixelScale);
    [[nodiscard]] PhantomCore::Visual2DNode &Node() const { return *box_; }
    // The picture that shows; none while there is none.
    [[nodiscard]] const std::optional<std::filesystem::path> &Shown() const noexcept { return shownPath_; }
    // How many images it holds now.
    [[nodiscard]] std::size_t HeldImages() const noexcept;

  private:
    struct Picture
    {
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> sprite;
        PhantomCore::ImageLease image;
    };
    void Fade(double elapsedSeconds);
    // Puts the read picture in place of the shown one, or nothing when it could not be read.
    void Change(const std::filesystem::path &path);
    void Read(const std::filesystem::path &path, float pixelScale);
    // Lays the picture's image out whole in the box.
    void Fit(Picture &picture);
    static void Drop(Picture &picture) noexcept;

    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    PhantomCore::Borrowed<const SkinSetSelection> skin_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> box_;
    std::vector<std::filesystem::path> pictures_;
    // The one that shows and the one it takes the place of while it fades.
    Picture shown_, former_;
    std::optional<std::filesystem::path> shownPath_;
    double fade_{FadeSeconds}; // Seconds since shown_ came.
    // The picture that comes next: its read, and the image once it is there.
    std::optional<ScreenImageRead> read_;
    std::optional<std::filesystem::path> readPath_;
    PhantomCore::ImageLease next_;
    bool triedDefault_{}, unreadable_{};
};
