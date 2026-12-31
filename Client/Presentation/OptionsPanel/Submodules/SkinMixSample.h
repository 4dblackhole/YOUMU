#pragma once
#include "SkinMixModel.h"
#include "SkinPreviewCell.h"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// The box of a place seen with a skin: its pictures in turn, or the button that plays the sounds of a place without any.
class SkinMixSample final
{
  public:
    // box: the row's node, whose Canvas goes after the sample; bounds are the box's own. model outlives the rows.
    SkinMixSample(OptionsContext &context, const SkinMixModel &model, PhantomCore::Visual2DNode &box,
                  PhantomCore::Rect bounds);

    // Another place or skin; none shows the place as it follows the one above. The same ones keep their picture until
    // the files are found again, as the choices may have changed.
    void Show(std::size_t place, std::optional<std::wstring> skin);
    // Shows nothing and lets go of its images until the next Show.
    void Clear() noexcept;
    // Finds the files of what it shows; false when they are found already.
    bool FindFiles();
    // step: which picture is due. pixelScale: screen pixels per unit of the box.
    void Update(std::size_t step, double elapsedSeconds, float pixelScale);
    [[nodiscard]] bool IsPlayButton(PhantomCore::NodeId node) const noexcept { return play_->Id() == node; }
    [[nodiscard]] std::vector<std::filesystem::path> Sounds() const;

  private:
    PhantomCore::Borrowed<OptionsContext> context_;
    PhantomCore::Borrowed<const SkinMixModel> model_;
    SkinPreviewCell cell_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> play_; // The row's.
    std::size_t place_{};
    std::optional<std::wstring> skin_;
    bool found_{true};
};
