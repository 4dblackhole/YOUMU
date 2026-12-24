#pragma once
#include "PhantomCore.h"

#include "Audio/ContinuingMusic.h"
#include "Mode/Results/IPlayResult.h"
#include "Records/PlayRecordStore.h"
#include "Records/RecordWriter.h"
#include <memory>
#include <optional>
#include <utility>

// What a play leaves for the next Scenes, used on the Scene thread: the one result waiting for the next result Scene,
// the save of its record, and the music a completed play left playing. The game client owns it and lends it to the Scenes that hand a result
// over (the play Scene after a play, game song select for an opened record); the result Scene factory takes the
// result out, the result Scene keeps the music going and leaves its save, and game song select takes the save and the music. The Scenes put their
// result here instead of calling back into the game client, so no callback that holds the game client is stored in the
// Scenes it owns.
class PlayResultSlot final
{
  public:
    struct Taken
    {
        std::unique_ptr<IPlayResult> result;
        // The result was shown before (a record from song select, a play whose replay ended), so the result screen does
        // not save it again.
        bool recorded{};
        // What keeps such a result's replay; a played result has its own.
        std::optional<PlayRecord> record;
    };

    // A finished play: the result screen saves its record.
    void PutPlayed(std::unique_ptr<IPlayResult> result) noexcept
    {
        result_ = std::move(result);
    }
    // Shown again, never saved again; record: see Taken.
    void PutRecorded(std::unique_ptr<IPlayResult> result, std::optional<PlayRecord> record = {}) noexcept
    {
        result_ = std::move(result);
        record_ = std::move(record);
        recorded_ = true;
    }
    // Empties the slot for the result Scene.
    [[nodiscard]] Taken Take() noexcept
    {
        return {std::move(result_), std::exchange(recorded_, false), std::exchange(record_, std::nullopt)};
    }
    [[nodiscard]] bool Empty() const noexcept { return result_ == nullptr; }

    // The save of the last played result, ended or not; a later one replaces it.
    void PutSave(std::shared_ptr<const RecordSave> save) noexcept { save_ = std::move(save); }
    // Song select takes it once, to show the record among the chart's; null when nothing was saved since.
    [[nodiscard]] std::shared_ptr<const RecordSave> TakeSave() noexcept { return std::exchange(save_, nullptr); }

    // A completed play's music, still playing; it replaces (stops) any music kept before.
    void PutMusic(std::optional<ContinuingMusic> music) noexcept { music_ = std::move(music); }
    // Song select takes the music to play it on; empty when none is kept or it played out.
    [[nodiscard]] std::optional<ContinuingMusic> TakeMusic() noexcept
    {
        std::optional<ContinuingMusic> taken = std::move(music_);
        music_.reset();
        return taken;
    }
    // The result screen's frame: the music eases its effects back and follows the player's music volume. Music that
    // played out is let go.
    void UpdateMusic(const double deltaSeconds, const float musicVolume)
    {
        if (music_ && !music_->Update(deltaSeconds, musicVolume))
            music_.reset();
    }
    // Another play starts (Retry) or the game shuts down: the music stops.
    void StopMusic() noexcept { music_.reset(); }
    [[nodiscard]] bool HasMusic() const noexcept { return music_.has_value(); }

  private:
    std::unique_ptr<IPlayResult> result_;
    // Shared with the record writer, which fills it, and the result Scene, which reports a failure.
    std::shared_ptr<const RecordSave> save_;
    // Owns the voice: dropping it stops the music.
    std::optional<ContinuingMusic> music_;
    bool recorded_{};
    std::optional<PlayRecord> record_;

  public:
    // Lends this object to PhantomCore::Borrowed; no Borrowed may still point at it when it goes.
    [[nodiscard]] const PhantomCore::BorrowAnchor &Borrows() const noexcept { return borrows_; }

  private:
    // The anchor: last member, so it is checked first when this object goes.
    [[msvc::no_unique_address]] PhantomCore::BorrowAnchor borrows_;
};
