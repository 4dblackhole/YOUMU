#pragma once
#include "GameFlow/GameplayLaunchRequest.h"
#include "GameFlow/ReplayLaunch.h"
#include "Editing/IEditorDocument.h"
#include "Mode/Submodules/PlaySession.h"
#include <memory>
#include <optional>
#include <utility>

// Used on the Scene thread. Consumers take a value snapshot on entry so a
// retained selector cannot mutate an already running play/editor session.
class GameplayLaunchStore final
{
  public:
    void Set(GameplayLaunchRequest request)
    {
        preparedSession_.reset();
        preparedDocument_.reset();
        replay_.reset();
        request_ = std::move(request);
    }
    // A replay of the play this store still holds the request of; its screen, music and Retry stay that play's.
    void SetReplay(ReplayLaunch replay)
    {
        preparedSession_.reset();
        replay_ = std::move(replay);
    }
    // The opened chart of a new play (PlaySessionLoader): a player's or, with Auto, the mode's own.
    void SetValidated(GameplayLaunchRequest request, PreparedPlay play)
    {
        Set(std::move(request));
        if (auto *const replay = std::get_if<ReplayLaunch>(&play))
            replay_ = std::move(*replay);
        else
            preparedSession_ = std::get<std::unique_ptr<PlaySession>>(std::move(play));
    }
    // The editor's document, opened by song select before the editor Scene is entered.
    void SetValidatedDocument(GameplayLaunchRequest request, std::unique_ptr<IEditorDocument> document)
    {
        Set(std::move(request));
        preparedDocument_ = std::move(document);
    }
    [[nodiscard]] std::unique_ptr<PlaySession> TakeValidatedSession() noexcept
    {
        return std::move(preparedSession_);
    }
    // Nothing for an ordinary play.
    [[nodiscard]] std::optional<ReplayLaunch> TakeReplay() noexcept
    {
        return std::exchange(replay_, std::nullopt);
    }
    [[nodiscard]] std::unique_ptr<IEditorDocument> TakeValidatedDocument() noexcept
    {
        return std::move(preparedDocument_);
    }
    [[nodiscard]] GameplayLaunchRequest Snapshot() const
    {
        return request_;
    }

  private:
    GameplayLaunchRequest request_;
    // Single-use transfer; the gameplay controller owns it after Scene entry.
    std::unique_ptr<PlaySession> preparedSession_;
    // Single-use transfer; the play Scene owns it after its entry.
    std::optional<ReplayLaunch> replay_;
    // Single-use transfer; the editor workspace owns it after Scene entry.
    std::unique_ptr<IEditorDocument> preparedDocument_;
};
