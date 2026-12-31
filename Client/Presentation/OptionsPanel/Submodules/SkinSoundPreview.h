#pragma once
#include "PhantomCore.h"

#include <cstddef>
#include <filesystem>
#include <memory>
#include <span>
#include <vector>

// Plays the sounds of a skin place one after another. Playing others ends the ones before.
class SkinSoundPreview final
{
  public:
    // audio: the engine's, which outlives the options panel and so this.
    explicit SkinSoundPreview(PhantomCore::AudioSystem &audio) : audio_(audio) {}
    ~SkinSoundPreview() { Stop(); }
    SkinSoundPreview(const SkinSoundPreview &) = delete;
    SkinSoundPreview &operator=(const SkinSoundPreview &) = delete;

    void Play(std::span<const std::filesystem::path> files, float volume);
    void Update(double elapsedSeconds);
    void Stop() noexcept;
    // How many sounds have not started yet.
    [[nodiscard]] std::size_t Waiting() const noexcept { return clips_.size() - started_; }

  private:
    PhantomCore::Borrowed<PhantomCore::AudioSystem> audio_;
    PhantomCore::AudioPlaybackManager playback_;
    std::vector<std::shared_ptr<PhantomCore::AudioClip>> clips_; // Shared with playback_ while they sound.
    std::size_t started_{};
    double untilNext_{};
    float volume_{};
};
