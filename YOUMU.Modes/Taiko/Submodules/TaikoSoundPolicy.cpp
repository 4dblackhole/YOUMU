#include "TaikoSoundPolicy.h"
#include "TaikoBuildSupport.h"

std::unique_ptr<const INoteSoundPolicy> MakeTapSoundPolicy(InternedNameTable &names, std::string soundId)
{
    auto policy = std::make_unique<MappedNoteSoundPolicy>();
    policy->Bind(SoundBinding{.eventType = NoteEventType::HitAccepted, .cue = Cue(names, std::move(soundId))});
    return policy;
}

std::unique_ptr<const INoteSoundPolicy> MakeBigSoundPolicy(InternedNameTable &names, std::string firstSoundId,
                                                           std::string secondSoundId)
{
    auto policy = std::make_unique<MappedNoteSoundPolicy>();
    policy->Bind(SoundBinding{.eventType = NoteEventType::HitAccepted,
                              .maximumGrade = JudgementGrade::Good,
                              .hitIndex = 0,
                              .cue = Cue(names, std::move(firstSoundId)),
                              .stopAfterMatch = true});
    policy->Bind(SoundBinding{.eventType = NoteEventType::HitAccepted,
                              .maximumGrade = JudgementGrade::Good,
                              .hitIndex = 1,
                              .cue = Cue(names, std::move(secondSoundId)),
                              .stopAfterMatch = true});
    return policy;
}

std::unique_ptr<const INoteSoundPolicy> MakeTickSoundPolicy(InternedNameTable &names, const std::string &soundId)
{
    auto policy = std::make_unique<MappedNoteSoundPolicy>();
    for (const TaikoAction action : {TaikoAction::Don, TaikoAction::Kat})
    {
        policy->Bind(SoundBinding{.eventType = NoteEventType::TickAccepted,
                                  .cue = Cue(names, soundId.empty() ? InputSound(action) : soundId, "TickSound"),
                                  .inputAction = ActionValue(action)});
    }
    return policy;
}

std::unique_ptr<const INoteSoundPolicy> MakeBalloonSoundPolicy(InternedNameTable &names, std::string soundId)
{
    auto policy = std::make_unique<MappedNoteSoundPolicy>();
    policy->Bind(SoundBinding{.eventType = NoteEventType::HitAccepted,
                              .cue = Cue(names, soundId.empty() ? DonHit : std::move(soundId), "TickSound")});
    policy->Bind(SoundBinding{.eventType = NoteEventType::Completed, .cue = Cue(names, BalloonPop)});
    return policy;
}

std::unique_ptr<const INoteSoundPolicy> MakeAlternatingSoundPolicy(InternedNameTable &names, const std::string &soundId)
{
    auto policy = std::make_unique<MappedNoteSoundPolicy>();
    for (const TaikoAction action : {TaikoAction::Don, TaikoAction::Kat})
    {
        policy->Bind(SoundBinding{.eventType = NoteEventType::HitAccepted,
                                  .cue = Cue(names, soundId.empty() ? InputSound(action) : soundId, "TickSound"),
                                  .stopAfterMatch = true,
                                  .inputAction = ActionValue(action)});
    }
    return policy;
}
