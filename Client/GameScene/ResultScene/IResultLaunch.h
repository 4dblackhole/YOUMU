#pragma once
#include "PhantomCore.h"
#include "Mode/Results/IPlayResult.h"
#include <memory>
#include <string>

// What the result screen's Retry and Replay buttons start. After the button the Scene asks every Update until it
// entered the play Scene or failed; while it loads the result stays on screen without input. A failure keeps the result
// and shows why.
class IResultLaunch
{
  public:
    struct Progress
    {
        enum class State
        {
            Loading,
            Entered, // A Scene change was requested; the Scene returns from its Update.
            Failed,
        };
        State state{State::Loading};
        std::string error; // Failed: the cause, UTF-8.
    };
    virtual ~IResultLaunch() = default;
    // result: the one on screen. A launch that brings it back later takes it when it enters; the object lives on.
    [[nodiscard]] virtual Progress Advance(PhantomCore::SceneManager &scenes, std::unique_ptr<IPlayResult> &result) = 0;
    virtual void Cancel() noexcept = 0;
};
