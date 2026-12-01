#pragma once
#include "Note/Submodules/NoteSoundPolicy.h"
#include <memory>
#include <string>

// Taiko's hit sound policies. The tick, balloon and alternating policies use the input's default sound for an
// empty soundId.
[[nodiscard]] std::unique_ptr<const INoteSoundPolicy> MakeTapSoundPolicy(std::string soundId);
[[nodiscard]] std::unique_ptr<const INoteSoundPolicy> MakeBigSoundPolicy(std::string soundId);
[[nodiscard]] std::unique_ptr<const INoteSoundPolicy> MakeTickSoundPolicy(const std::string &soundId);
[[nodiscard]] std::unique_ptr<const INoteSoundPolicy> MakeBalloonSoundPolicy(std::string soundId);
[[nodiscard]] std::unique_ptr<const INoteSoundPolicy> MakeAlternatingSoundPolicy(const std::string &soundId);
