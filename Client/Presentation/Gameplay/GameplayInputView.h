#pragma once

#include "PhantomCore.h"
#include "App/SkinSetSelection.h"
#include "GameFlow/PlayInputSource.h"
#include "Mode/ModeInputLayout.h"
#include <array>

// Owns the state of the existing four-key presentation. Nodes are borrowed
// from the Presenter's Canvas and are released by that Canvas.
class GameplayInputView final
{
public:
    void Initialize(PhantomCore::ScreenVisual2DManager& visuals, const SkinSetSelection& skin,
        PhantomCore::Visual2DNode& inputPanel);
    // state: keys of the session that has this layout.
    void Update(const ModeInputLayout& layout, const PlayKeyState& state, double deltaSeconds);
    void Shutdown() noexcept;

private:
    // A white light over one key: a press turns it on and it fades out in KeyPressFlashDurationSeconds.
    struct KeyFlash
    {
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> node;
        double remainingSeconds{};
    };
    static void UpdateFlash(KeyFlash& flash, bool pressedNow, double deltaSeconds);

    std::array<PhantomCore::Borrowed<PhantomCore::Visual2DNode>, 4> keyIndicators_{};
    std::array<PhantomCore::Borrowed<PhantomCore::Visual2DNode>, 4> keyGlows_{};
    std::array<KeyFlash, 4> keyPressFlashes_{};    // The primary key's cross.
    std::array<KeyFlash, 4> keySubPressFlashes_{}; // The auxiliary keys' smaller light, under the cross.
    // The images the nodes draw; Shutdown keeps them (see GameplayPresenter).
    PhantomCore::ImageLease keyLight_, keyPressFlash_, keySubPressFlash_;
    std::array<PhantomCore::ImageLease, 4> keyFaces_;
};
