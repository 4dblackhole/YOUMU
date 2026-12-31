#include "SkinSoundPreview.h"
#include "GameLog/GameLog.h"
#include "Utf8/Utf8.h"

#include <string>
#include <utility>
#include <variant>

using namespace PhantomCore;

namespace
{
    // From the start of one sound to the start of the next: hit sounds are shorter than this.
    constexpr double SecondsBetween = .4;
} // namespace

void SkinSoundPreview::Play(const std::span<const std::filesystem::path> files, const float volume)
{
    Stop();
    volume_ = volume;
    for (const auto &file : files)
    {
        auto loaded = audio_->LoadSound(file, AudioLoadMode::SampleAsync);
        if (const auto *const reason = std::get_if<std::string>(&loaded))
            game_log::Write("skin sound not played: " + utf8::PathToUtf8Lossy(file) + ": " + *reason);
        else
            clips_.push_back(std::get<std::unique_ptr<AudioClip>>(std::move(loaded)));
    }
}

void SkinSoundPreview::Update(const double elapsedSeconds)
{
    playback_.Update();
    untilNext_ -= elapsedSeconds;
    if (Waiting() == 0 || untilNext_ > 0)
        return;
    const auto &clip = clips_[started_];
    const auto status = clip->Poll();
    if (status == AudioClipStatus{AudioClipLoadState::Loading})
        return;
    ++started_;
    if (status != AudioClipStatus{AudioClipLoadState::Ready})
        return;
    AudioPlaybackSettings settings;
    settings.volume = volume_;
    static_cast<void>(playback_.Play(clip, settings, nullptr));
    untilNext_ = SecondsBetween;
}

void SkinSoundPreview::Stop() noexcept
{
    playback_.StopAll();
    // One that still loads is let go without waiting for its read.
    for (auto &clip : clips_)
        audio_->DiscardClip(std::move(clip));
    clips_.clear();
    started_ = 0;
    untilNext_ = 0;
}
