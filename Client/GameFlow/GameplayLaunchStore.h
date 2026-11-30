#pragma once
#include "GameFlow/GameplayLaunchRequest.h"
#include "Editing/IEditorDocument.h"
#include "Mode/Submodules/PlaySession.h"
#include <memory>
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
        request_ = std::move(request);
    }
    void SetValidated(GameplayLaunchRequest request, std::unique_ptr<PlaySession> session)
    {
        Set(std::move(request));
        preparedSession_ = std::move(session);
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
    // Single-use transfer; the editor workspace owns it after Scene entry.
    std::unique_ptr<IEditorDocument> preparedDocument_;
};
