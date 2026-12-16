#pragma once
#include "Note/Submodules/NoteSoundPolicy.h"
#include <memory>
#include <string>

// Taiko's hit sound policies. The tick, balloon and alternating policies use the input's default sound for an
// empty soundId.
[[nodiscard]] std::unique_ptr<const INoteSoundPolicy> MakeTapSoundPolicy(InternedNameTable &names, std::string soundId);
// A big note: its own sound on the first accepted hit, the ordinary note's sound on the second, so both hits are heard.
[[nodiscard]] std::unique_ptr<const INoteSoundPolicy> MakeBigSoundPolicy(InternedNameTable &names,
                                                                         std::string firstSoundId,
                                                                         std::string secondSoundId);
[[nodiscard]] std::unique_ptr<const INoteSoundPolicy> MakeTickSoundPolicy(InternedNameTable &names,
                                                                          const std::string &soundId);
[[nodiscard]] std::unique_ptr<const INoteSoundPolicy> MakeBalloonSoundPolicy(InternedNameTable &names,
                                                                             std::string soundId);
[[nodiscard]] std::unique_ptr<const INoteSoundPolicy> MakeAlternatingSoundPolicy(InternedNameTable &names,
                                                                                 const std::string &soundId);
