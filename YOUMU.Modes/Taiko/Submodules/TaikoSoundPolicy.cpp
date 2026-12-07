#include "TaikoSoundPolicy.h"
#include "TaikoBuildSupport.h"

std::unique_ptr<const INoteSoundPolicy> MakeTapSoundPolicy(std::string soundId)
{
    auto policy = std::make_unique<MappedNoteSoundPolicy>();
    policy->Bind(
        SoundBinding{.eventType = NoteEventType::HitAccepted, .cue = Cue(std::move(soundId))});
    return policy;
}

std::unique_ptr<const INoteSoundPolicy> MakeBigSoundPolicy(std::string firstSoundId, std::string secondSoundId)
{
    auto policy = std::make_unique<MappedNoteSoundPolicy>();
    policy->Bind(SoundBinding{.eventType = NoteEventType::HitAccepted,
                                      .maximumGrade = JudgementGrade::Good,
                                      .hitIndex = 0,
                                      .cue = Cue(std::move(firstSoundId)),
                                      .stopAfterMatch = true});
    policy->Bind(SoundBinding{.eventType = NoteEventType::HitAccepted,
                                      .maximumGrade = JudgementGrade::Good,
                                      .hitIndex = 1,
                                      .cue = Cue(std::move(secondSoundId)),
                                      .stopAfterMatch = true});
    return policy;
}

std::unique_ptr<const INoteSoundPolicy> MakeTickSoundPolicy(const std::string &soundId)
{
    auto policy = std::make_unique<MappedNoteSoundPolicy>();
    for (const TaikoAction action : {TaikoAction::Don, TaikoAction::Kat})
    {
        policy->Bind(SoundBinding{
            .eventType = NoteEventType::TickAccepted,
            .cue = Cue(soundId.empty() ? InputSound(action) : soundId, "TickSound"),
            .inputAction = ActionValue(action)});
    }
    return policy;
}

std::unique_ptr<const INoteSoundPolicy> MakeBalloonSoundPolicy(std::string soundId)
{
    auto policy = std::make_unique<MappedNoteSoundPolicy>();
    policy->Bind(SoundBinding{
        .eventType = NoteEventType::HitAccepted,
        .cue = Cue(soundId.empty() ? DonHit : std::move(soundId), "TickSound")});
    policy->Bind(SoundBinding{.eventType = NoteEventType::Completed,
                                      .cue = Cue(BalloonPop)});
    return policy;
}

std::unique_ptr<const INoteSoundPolicy> MakeAlternatingSoundPolicy(
    const std::string &soundId)
{
    auto policy = std::make_unique<MappedNoteSoundPolicy>();
    for (const TaikoAction action : {TaikoAction::Don, TaikoAction::Kat})
    {
        policy->Bind(SoundBinding{
            .eventType = NoteEventType::HitAccepted,
            .cue = Cue(soundId.empty() ? InputSound(action) : soundId, "TickSound"),
            .stopAfterMatch = true,
            .inputAction = ActionValue(action)});
    }
    return policy;
}
