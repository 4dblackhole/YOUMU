#pragma once
#include "App/SkinPlaces.h"
#include "OptionsCategory.h"
#include "Presentation/RowPool.h"
#include "Presentation/UiModal.h"
#include "SkinPreviewCell.h"
#include "SkinSoundPreview.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The window that chooses a skin for each place of the skin tree. On the left the tree with the skin each place shows;
// on the right the skins to choose from for the place chosen there, and under them the places right below it, each with
// a list of its own. A choice is used and saved at once. Reset lets the chosen place and all below it follow again.
// Every box shows the pictures of its place in turn (SkinPreviewCell), all by one clock, so the skins can be compared; a
// place of sounds has a button that plays them.
class SkinMixDialog final
{
  public:
    // How long each picture of a place is due.
    static constexpr double StepSeconds = 2;

    // context: the options panel's, which outlives its categories and so this window.
    explicit SkinMixDialog(OptionsContext &context);
    SkinMixDialog(const SkinMixDialog &) = delete;
    SkinMixDialog &operator=(const SkinMixDialog &) = delete;

    void Open();
    void Close() noexcept;
    [[nodiscard]] bool IsOpen() const noexcept { return modal_.IsVisible(); }
    [[nodiscard]] const PhantomCore::Visual2DNode *Panel() const noexcept;
    void RefreshTexts();
    // Once in each Update while it is open: the rows in view, their pictures and the sounds.
    void Update(double elapsedSeconds);
    [[nodiscard]] bool ProcessAction(const PhantomCore::Action &action);
    // Enter and Escape: both close it, as every choice is already in use.
    void ProcessInput(const PhantomCore::InputState &input, const PhantomCore::KeyboardResult &keys);
    [[nodiscard]] bool WasDismissed(const PhantomCore::Action &action) const noexcept
    {
        return modal_.WasDismissed(action);
    }
    // How many images its boxes hold now.
    [[nodiscard]] std::size_t HeldImages();

  private:
    using Node = PhantomCore::Borrowed<PhantomCore::Visual2DNode>;
    struct PlaceRow
    {
        Node box, fold, foldIcon, name, dot, skin;
    };
    // The box of a place seen with a skin: its pictures, or the button that plays its sounds.
    struct Sample
    {
        SkinPreviewCell cell;
        Node play;
        // What it stands for; its files are found again when this or the choices change.
        std::size_t place{};
        std::optional<std::wstring> skin;
        bool found{};
    };
    struct CandidateRow
    {
        Node box, name, follows, check;
        Sample sample;
    };
    struct PartRow
    {
        Node box, name, list, rule;
        Sample sample;
    };

    [[nodiscard]] PlaceRow MakePlaceRow(PhantomCore::Visual2DNode &box);
    [[nodiscard]] CandidateRow MakeCandidateRow(PhantomCore::Visual2DNode &box);
    [[nodiscard]] PartRow MakePartRow(PhantomCore::Visual2DNode &box);
    [[nodiscard]] Sample MakeSample(PhantomCore::Visual2DNode &box, PhantomCore::Rect bounds);
    void Layout();
    // The room of the skins and of the places below, by how many there are of each.
    void LayoutLists();
    void ListPlaces();
    void AddPlaces(std::size_t place);
    void ShowTitle();
    // What stands behind another text moves to its end once the renderer has measured it.
    void PlaceTitle();
    static void PlaceFollowed(const CandidateRow &row);
    void ShowPlace(PlaceRow &row, std::size_t place);
    void ShowCandidate(CandidateRow &row, std::size_t index);
    void ShowPart(PartRow &row, std::size_t place);
    // Gives a row's box another place or skin; the same one keeps its picture until its files are found again.
    void ShowSample(Sample &sample, std::size_t place, std::optional<std::wstring> skin);
    void FollowRows();
    // Finds the files of one box a call: a skin's list of files is read from disk the first time it is asked.
    void FindFiles();
    void FindFiles(Sample &sample);
    void PlaySounds(const Sample &sample);

    void ChoosePlace(std::size_t place);
    void ToggleFold(std::size_t place);
    void ChooseSkin(std::size_t place, std::optional<std::wstring> skin);
    void Reset();
    void Save(const std::vector<SkinChoiceChange> &changes);
    [[nodiscard]] bool ProcessClick(PhantomCore::NodeId source);

    [[nodiscard]] const SkinPlace &Place(const std::size_t index) const { return places_.All()[index]; }
    [[nodiscard]] std::wstring NameOf(std::size_t place) const;
    [[nodiscard]] std::wstring SameAs(std::size_t place) const;
    // The skin chosen for the place itself; none when it follows the one above.
    [[nodiscard]] std::optional<std::wstring> ChosenSkin(std::size_t place) const;
    // The skin the place shows: its own, or the one of the nearest place above that has one.
    [[nodiscard]] std::wstring ShownSkin(std::string_view place) const;
    // The entries of the lists of skins: one that follows, but for the whole, and each skin.
    [[nodiscard]] std::vector<std::optional<std::wstring>> CandidatesOf(std::size_t place) const;

    OptionsContext &context_;
    const SkinPlaces places_;
    std::vector<std::wstring> skins_; // As of the last Open.
    UiModal modal_;
    // Nodes of the modal's body, which owns them.
    Node treeFrame_, titleAbove_, title_, listFrame_;
    RowPool<PlaceRow> tree_;
    RowPool<CandidateRow> candidates_;
    RowPool<PartRow> parts_;
    std::vector<bool> open_;             // The places that show what is below them.
    std::vector<std::size_t> listed_;    // The places the tree shows, from top to bottom.
    std::vector<std::optional<std::wstring>> choices_; // The candidates_' entries.
    std::size_t place_{};                // The chosen one.
    double shownSeconds_{};              // Since the place was chosen.
    SkinSoundPreview sounds_;
};
