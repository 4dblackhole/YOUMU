#pragma once
#include "GameFlow/ReplayLaunch.h"
#include "Mode/Replay/ReplayPlayback.h"
#include "PhantomCore.h"
#include "Presentation/UiTheme.h"
#include "ReplayControls.h"
#include "Texts/TextCatalog.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class GameplaySessionController;
class PlayResultSlot;

// The play Scene's part that only a replay has: its controls, the HP it shows and where it leads. The Scene has taken
// the session and the steps to the controller, which plays them; this performs what the user asks of it there.
class ReplayStage final
{
  public:
    enum class Leaving
    {
        Ended, // At the replay's end.
        Back
    };

    // launch: what is left of it without the session and the steps. visuals, theme, texts: the game client's, which
    // outlive every Scene.
    ReplayStage(ReplayLaunch launch, PhantomCore::ScreenVisual2DManager &visuals, const UiTheme &theme,
                const TextCatalog &texts);

    // The bar and the clock start where the attempt did, or earlier when this window shows the first note only later than
    // the attempt's did (another shape of window or skin). Returns that time.
    RhythmTime StartBy(const RhythmTime firstNoteHidden) noexcept
    {
        span_.start = std::min(span_.start, firstNoteHidden);
        return span_.start;
    }
    [[nodiscard]] const RecordedHp &Hp() const noexcept { return hp_; }

    // Shows the controls once the attempt runs, takes this frame's input and performs it on the controller. Back wins
    // over everything else asked in the same frame.
    [[nodiscard]] std::optional<Leaving> Update(const PhantomCore::UpdateContext &context,
                                                GameplaySessionController &controller,
                                                PhantomCore::WindowResolution window);
    // Hands the result on as one shown before (PlayResultSlot::PutRecorded) and names the Scene that comes next.
    [[nodiscard]] std::string_view Leave(Leaving leaving, PlayResultSlot &results);
    void OnResize(std::uint32_t width, std::uint32_t height) { controls_.OnResize(width, height); }
    void Hide() noexcept { controls_.Hide(); }
    void Shutdown() noexcept { controls_.Shutdown(); }

  private:
    void Perform(const ReplayCommands &commands, const PhantomCore::UpdateContext &context,
                 GameplaySessionController &controller);

    PhantomCore::Borrowed<const TextCatalog> texts_;
    ReplayControls controls_;
    RecordedHp hp_;
    std::vector<PlayControlEvent> marks_;
    ReplaySpan span_;
    std::string tagKey_;
    std::unique_ptr<IPlayResult> result_;
    std::optional<PlayRecord> record_;
    bool backToResult_{true};
    bool playing_{true}; // What the user wants, also while the music is prepared.
    double speed_{replay_controls::NormalSpeed};
};
