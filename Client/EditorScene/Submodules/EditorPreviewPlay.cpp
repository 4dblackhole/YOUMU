#include "EditorPreviewPlay.h"
#include "GameFlow/AutoPlayLaunch.h"
#include "Mode/PlayGameModeFactory.h"
#include <utility>

void EditorPreviewPlay::SetLive(const bool live) noexcept
{
    forced_ = live && !live_;
    live_ = live;
}

void EditorPreviewPlay::Watch(const IEditorContext &state, const std::string_view mode, const Clock::time_point now)
{
    const EditorDocumentKey key = state.DocumentKey();
    if (watched_ != key)
    {
        watched_ = key;
        changedAt_ = now;
    }
    if (!live_ || job_.Busy() || compiled_ == key)
        return;
    // The first document and the one Live was turned on for compile at once; an edit waits for the ones after it.
    const bool waited = now - changedAt_ >= QuietTime;
    if (compiled_ && !forced_ && !waited)
        return;
    Start(state, mode);
}

void EditorPreviewPlay::Start(const IEditorContext &state, const std::string_view mode)
{
    forced_ = false;
    compiled_ = state.DocumentKey();
    ++compiles_;
    // The worker gets copies of the documents and nothing of the editor's (ChartLoadWorkers).
    job_ = StartChartLoad(workers_, [mode = std::string(mode), pattern = state.Document().Pattern(),
                                     effects = state.Document().Effects()](const std::stop_token stop) -> Compiled {
        const auto playMode = TryCreatePlayGameMode(mode);
        if (!playMode)
            return std::nullopt;
        auto judged = playMode->CreateSession(pattern, effects, stop);
        auto shown = playMode->CreateSession(pattern, effects, stop);
        if (!judged.Succeeded() || !shown.Succeeded())
            return std::nullopt;
        Play play;
        // The shown session takes the keys the perfect play presses, as an auto play's does.
        if (auto launch = OpenAutoPlay(*playMode, *judged.session, std::move(shown.session)))
        {
            play.session = std::move(launch->replay.session);
            play.playback.emplace(std::move(launch->replay.script.steps));
        }
        else
            play.session = std::move(judged.session);
        return play;
    });
}

bool EditorPreviewPlay::Collect()
{
    auto compiled = job_.Poll();
    if (!compiled)
        return false;
    // A document the mode cannot play shows nothing rather than an older chart.
    retired_ = std::move(play_);
    play_ = std::move(*compiled);
    if (play_ && play_->session)
        play_->automation.emplace(*play_->session);
    keys_ = {};
    return true;
}

bool EditorPreviewPlay::MoveTo(const RhythmTime time, const bool playing,
                               const std::function<void(const GameplayNoteFeedback &)> &feedback)
{
    keys_.pressed.Clear();
    retired_.reset();
    if (!play_ || !play_->playback)
        return false;
    auto &playback = *play_->playback;
    auto &session = *play_->session;
    const bool forward = playing && play_->time && time >= *play_->time;
    play_->time = time;
    if (!forward)
    {
        playback.MoveTo(session, time);
        keys_.held = playback.HeldKeys();
        return true;
    }
    while (auto played = playback.Next(session, time))
    {
        if (played->pressedKey)
            keys_.pressed.Insert(*played->pressedKey);
        feedback({played->pressedKey.has_value(), std::move(played->result)});
    }
    keys_.held = playback.HeldKeys();
    return false;
}

void EditorPreviewPlay::Reset() noexcept
{
    job_.Cancel();
    play_.reset();
    retired_.reset();
    compiled_.reset();
    watched_.reset();
    keys_ = {};
    forced_ = false;
}
