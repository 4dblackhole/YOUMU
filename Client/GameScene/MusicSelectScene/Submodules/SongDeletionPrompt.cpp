#include "SongDeletionPrompt.h"
#include "SongSelectionText.h"
#include <exception>
#include <utility>
#include <variant>

using namespace song_select;

namespace
{
    // The confirmation's buttons: Delete sits apart at the left; Cancel takes Enter and Esc.
    constexpr std::size_t DeleteButton = 0;
}

AlertContent SongDeletionPrompt::Question(std::wstring title, std::wstring message, std::wstring detail) const
{
    return {AlertKind::Warning,
            std::move(title),
            std::move(message),
            std::move(detail),
            {{Text("SongMenu.delete"), false, true, false}, {Text("SongMenu.cancel"), true, false, true}}};
}

AlertContent SongDeletionPrompt::Failure(const std::string &problem) const
{
    return {AlertKind::Error,
            Text("SongMenu.deleteFailedTitle"),
            Text("SongMenu.deleteFailedMessage"),
            DecodeDisplayText(problem),
            {{Text("Alert.ok"), true}}};
}

AlertContent SongDeletionPrompt::AskForSong(const SongCatalogEntry &song, const std::optional<std::size_t> pattern,
                                            const TextNotation notation, const std::filesystem::path &songsRoot)
{
    Drop();
    // A real error (a path Windows cannot resolve) is reported the same way as a refused plan.
    try
    {
        auto planned = pattern ? PlanDifficultyDeletion(song, *pattern, songsRoot) : PlanSongDeletion(song, songsRoot);
        if (const auto *refused = std::get_if<std::string>(&planned))
            return Failure(*refused);
        auto &deletion = std::get<SongDeletion>(planned);
        // The detail names what goes: the song (and difficulty), then the paths under Songs.
        std::wstring name = SongTitle(song, notation);
        if (pattern)
            name += L" [" + PatternName(song.patterns[*pattern], notation) + L"]";
        auto question = Question(Text(pattern ? "SongMenu.deleteDifficultyTitle" : "SongMenu.deleteSongTitle"),
                                 Text(pattern ? "SongMenu.deleteDifficultyMessage" : "SongMenu.deleteSongMessage"),
                                 name + L"\n" + DeletionListing(deletion, songsRoot));
        waiting_.files = std::move(deletion);
        return question;
    }
    catch (const std::exception &error) // style-allow(catch): a path Windows cannot resolve throws while the plan is made; shown as a refusal.
    {
        return Failure(error.what());
    }
}

AlertContent SongDeletionPrompt::AskForRecord(const std::int64_t id, std::wstring detail)
{
    Drop();
    waiting_.record = id;
    return Question(Text("Records.deleteTitle"), Text("Records.deleteMessage"), std::move(detail));
}

void SongDeletionPrompt::Drop() noexcept
{
    waiting_.files.reset();
    waiting_.record.reset();
}

SongDeletionPrompt::Approved SongDeletionPrompt::Answer(const std::optional<std::size_t> chosen)
{
    if (!chosen)
        return {};
    auto asked = std::exchange(waiting_, {});
    if (*chosen != DeleteButton)
        return {};
    return asked;
}
