#pragma once
#include "PhantomCore.h"
#include <string>

// The result screen's Retry. After the button the Scene asks every Update until the retry entered the play Scene
// or failed; while it loads the result stays on screen without input. A failure keeps the result and shows why.
class IResultRetry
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
        std::string error; // Failed: the cause as the loader reported it.
    };
    virtual ~IResultRetry() = default;
    [[nodiscard]] virtual Progress Advance(PhantomCore::SceneManager &scenes) = 0;
    virtual void Cancel() noexcept = 0;
};
