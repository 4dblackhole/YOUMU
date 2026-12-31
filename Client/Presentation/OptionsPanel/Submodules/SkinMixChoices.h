#pragma once
#include "Presentation/RowPool.h"
#include "SkinMixModel.h"
#include "SkinMixSample.h"
#include "SkinSoundPreview.h"

#include <cstddef>
#include <optional>

// The right side of the window that mixes skins, for the model's chosen place: the skins it can take, and under them the
// places right below it, each with a list of its own. It owns what is previewed: every box shows the pictures of its
// place in turn, all by one clock, so the skins can be compared, and a place of sounds has a button that plays them.
// What the player chooses here is told to the dialog, which uses it.
class SkinMixChoices final
{
  public:
    // How long each picture of a place is due.
    static constexpr double StepSeconds = 2;

    // body: the window's node, whose Canvas goes after this. model outlives it.
    SkinMixChoices(OptionsContext &context, const SkinMixModel &model, PhantomCore::Visual2DNode &body);

    // bounds are the body's own.
    void SetBounds(PhantomCore::Rect bounds);
    // The model has another chosen place, or other skins: from its first picture, with the chosen skin in view.
    void ShowPlace();
    // The names or the choices changed: Follow fills every row again.
    void ShowAgain();
    // Fills the rows that came into view.
    void Follow();
    // Once in each Update while the window is open. pixelScale: screen pixels per unit of the body.
    void Update(double elapsedSeconds, float pixelScale);
    // The window closes: the lists, the sounds and every image go.
    void Clear() noexcept;

    // The choice the player made with this action, if it is one of a list here.
    [[nodiscard]] std::optional<SkinChoiceChange> ChoiceOf(const PhantomCore::Action &action);
    // Plays the sounds of the box whose button this is; false when it is none.
    bool PlaySounds(PhantomCore::NodeId node);

  private:
    using Node = PhantomCore::Borrowed<PhantomCore::Visual2DNode>;
    struct CandidateRow
    {
        Node box, name, follows, check;
        SkinMixSample sample;
    };
    struct PartRow
    {
        Node box, name, list, rule;
        SkinMixSample sample;
    };

    [[nodiscard]] CandidateRow MakeCandidateRow(PhantomCore::Visual2DNode &box);
    [[nodiscard]] PartRow MakePartRow(PhantomCore::Visual2DNode &box);
    // The room of the skins and of the places below, by how many there are of each.
    void LayoutLists();
    void ShowTitle();
    // What stands behind another text moves to its end once the renderer has measured it.
    void PlaceTitle();
    static void PlaceFollowed(const CandidateRow &row);
    void ShowCandidate(CandidateRow &row, std::size_t index);
    void ShowPart(PartRow &row, std::size_t place);
    // Finds the files of one box a call: a skin's list of files is read from disk the first time it is asked.
    void FindFiles();
    [[nodiscard]] const SkinPlace &ChosenPlace() const { return model_->Place(model_->ChosenPlace()); }
    // each(sample) for the boxes of both lists that show something.
    template <class Each> void ForEachSample(Each &&each)
    {
        const auto ofRow = [&each](auto &row, std::size_t) { each(row.sample); };
        candidates_.ForEach(ofRow);
        parts_.ForEach(ofRow);
    }

    PhantomCore::Borrowed<OptionsContext> context_;
    PhantomCore::Borrowed<const SkinMixModel> model_;
    // Nodes of the body, which owns them.
    Node titleAbove_, title_, frame_;
    RowPool<CandidateRow> candidates_;
    RowPool<PartRow> parts_;
    PhantomCore::Rect bounds_{};
    double shownSeconds_{}; // Since the place was chosen.
    SkinSoundPreview sounds_;
};
