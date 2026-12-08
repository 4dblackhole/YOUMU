#pragma once
#include "Catalog/SongCatalog.h"
#include "GameFlow/SongDeletion.h"
#include "Model/Submodules/NotationText.h"
#include "Presentation/UiAlert.h"
#include "Texts/TextCatalog.h"
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

// What the shown confirmation would delete: files of a song or chart, or one play record. It writes the question
// and gives back what the user approved; it deletes nothing itself.
class SongDeletionPrompt final
{
  public:
    struct Approved
    {
        std::optional<SongDeletion> files;
        std::optional<std::int64_t> record;
    };

    // texts: the game client's, which outlives every Scene.
    explicit SongDeletionPrompt(const TextCatalog &texts) noexcept : texts_(texts) {}
    // The question about `song`, or about one of its charts. A delete that cannot be planned gives an error to
    // show instead, and nothing waits for an answer.
    [[nodiscard]] AlertContent AskForSong(const SongCatalogEntry &song, std::optional<std::size_t> pattern,
                                          TextNotation notation, const std::filesystem::path &songsRoot);
    // The question about record `id`; detail: what tells this play apart from the others.
    [[nodiscard]] AlertContent AskForRecord(std::int64_t id, std::wstring detail);
    // Another alert takes the place of the question: what was asked may not be approved any more.
    void Drop() noexcept;
    // The button the user chose, or none yet. Only Delete deletes; Cancel, Enter and Esc leave everything.
    [[nodiscard]] Approved Answer(std::optional<std::size_t> chosen);

  private:
    [[nodiscard]] std::wstring Text(const char *key) const { return std::wstring(texts_->Get(key)); }
    [[nodiscard]] AlertContent Question(std::wstring title, std::wstring message, std::wstring detail) const;
    [[nodiscard]] AlertContent Failure(const std::string &problem) const;

    PhantomCore::Borrowed<const TextCatalog> texts_;
    Approved waiting_;
};
