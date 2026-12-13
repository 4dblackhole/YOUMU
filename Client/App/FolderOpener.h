#pragma once

#include "PhantomCore.h"

#include <atomic>
#include <filesystem>
#include <optional>
#include <thread>

// Opens a folder for the player (a toast's click). Tests give a fake so no Explorer window opens.
class IFolderOpener
{
  public:
    // Returns at once; the folder opens, or the failure is logged.
    virtual void Open(const std::filesystem::path &folder) = 0;

  protected:
    ~IFolderOpener() = default;

  public:
    // Lends this object to PhantomCore::Borrowed; no Borrowed may still point at it when it goes.
    [[nodiscard]] const PhantomCore::BorrowAnchor &Borrows() const noexcept { return borrows_; }

  private:
    // The anchor, in the interface so every implementation lends itself. It is checked after the implementation's
    // members are gone.
    [[msvc::no_unique_address]] PhantomCore::BorrowAnchor borrows_;
};

// Opens folders in Explorer on its own thread, so the game loop never waits for the shell. One open at a time: a
// request while one is starting is dropped (its window is already coming). A missing folder opens its nearest
// existing parent. A failure only reaches the game log. The game client (YOUMUGame) owns one as a value member;
// the destructor waits for an open that is starting.
class ExplorerFolderOpener final : public IFolderOpener
{
  public:
    ExplorerFolderOpener() = default;
    ExplorerFolderOpener(const ExplorerFolderOpener &) = delete;
    ExplorerFolderOpener &operator=(const ExplorerFolderOpener &) = delete;
    ~ExplorerFolderOpener() = default;

    void Open(const std::filesystem::path &folder) override;

  private:
    // True from a request until its thread has asked the shell.
    std::atomic<bool> opening_{};
    // Declared last: joined before opening_ is destroyed.
    std::jthread thread_;
};

// folder, or its nearest parent that exists; none when no part of it does.
[[nodiscard]] std::optional<std::filesystem::path> NearestExistingFolder(const std::filesystem::path &folder);
