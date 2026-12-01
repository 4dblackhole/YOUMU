#pragma once
#include "Mode/Results/IPlayResult.h"
#include <memory>
#include <utility>

// The one result waiting for the next result Scene, used on the Scene thread. The game client owns it and lends it
// to the Scenes that hand a result over (the play Scene after a play, game song select for an opened record); the
// result Scene factory takes it out. The Scenes put their result here instead of calling back into the game client,
// so no callback that holds the game client is stored in the Scenes it owns.
class PlayResultSlot final
{
  public:
    struct Taken
    {
        std::unique_ptr<IPlayResult> result;
        // The result came from a record (song select), so the result screen does not save it again.
        bool recorded{};
    };

    // A finished play: the result screen saves its record.
    void PutPlayed(std::unique_ptr<IPlayResult> result) noexcept
    {
        result_ = std::move(result);
    }
    // A record opened from song select: shown again, never saved again.
    void PutRecorded(std::unique_ptr<IPlayResult> result) noexcept
    {
        result_ = std::move(result);
        recorded_ = true;
    }
    // Empties the slot for the result Scene.
    [[nodiscard]] Taken Take() noexcept
    {
        return {std::move(result_), std::exchange(recorded_, false)};
    }
    [[nodiscard]] bool Empty() const noexcept { return result_ == nullptr; }

  private:
    std::unique_ptr<IPlayResult> result_;
    bool recorded_{};
};
