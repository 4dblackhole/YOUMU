#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <utility>
#include <vector>

// What part of the editor's state changed. Each part of the screen remembers the numbers it showed and redraws only
// when one of them moved (EditorRevisions); the workspace raises them and knows nothing of the screen.
enum class EditorChange : std::uint8_t
{
    Document,  // The chart was edited or replaced.
    Time,      // The cursor or the playback position.
    Selection, // Notes, list rows or the audio range.
    Layout,    // The tab, the open panel, the Compose view.
    Forms,     // The Timing and effect drafts.
    Score,     // The division, the spacing, the first measure, the score's scroll and zoom.
    Transport, // Playing, its rate, the metronome, the audio window.
    Status,    // The status line.
    Mode,      // The mode's own state (tool, placement, variant).
    Timeline,  // The timeline's range beyond the chart: the music's length once playback opened it.
    Lists,     // The open panel's list scrolled.
    Count,
};

// One number per EditorChange, raised by the workspace. A value type the workspace owns.
class EditorRevisions final
{
  public:
    // Count names no part: raising it changes nothing.
    void Raise(const EditorChange change) noexcept
    {
        if (change < EditorChange::Count)
            ++values_[Index(change)];
    }
    // Every part: the old full rebuild's request, kept while the screen still rebuilds as one.
    void RaiseAll() noexcept
    {
        for (auto &value : values_)
            ++value;
    }
    [[nodiscard]] std::uint64_t Of(const EditorChange change) const noexcept
    {
        return change < EditorChange::Count ? values_[Index(change)] : 0;
    }

  private:
    [[nodiscard]] static constexpr std::size_t Index(const EditorChange change) noexcept
    {
        return static_cast<std::size_t>(change);
    }
    std::array<std::uint64_t, static_cast<std::size_t>(EditorChange::Count)> values_{};
};

// What one part of the screen showed last: the numbers of its own parts, the texts' revision and the frame's width.
// Moved says whether to redraw and remembers the new values; the first call always moves.
class EditorRevisionWatch final
{
  public:
    explicit EditorRevisionWatch(const std::initializer_list<EditorChange> parts) : parts_(parts) {}

    [[nodiscard]] bool Moved(const EditorRevisions &revisions, const std::uint64_t texts, const float width)
    {
        bool moved = !width_.has_value() || *width_ != width;
        moved = moved || texts_ != texts;
        seen_.resize(parts_.size());
        for (std::size_t index = 0; index < parts_.size(); ++index)
        {
            const std::uint64_t value = revisions.Of(parts_[index]);
            moved = moved || seen_[index] != value;
            seen_[index] = value;
        }
        texts_ = texts;
        width_ = width;
        return moved;
    }
    // The next Moved redraws (a part rebuilt its nodes).
    void Forget() noexcept { width_.reset(); }

  private:
    std::vector<EditorChange> parts_;
    std::vector<std::uint64_t> seen_;
    std::uint64_t texts_{};
    std::optional<float> width_;
};

// The watches of an object's parts (Part: its enum, ending in Count), and how many times each part showed again (a
// test sees that unrelated changes leave a part alone).
template <typename Part> class EditorPartWatches final
{
  public:
    static constexpr std::size_t PartCount = static_cast<std::size_t>(Part::Count);
    // watches: in Part order.
    explicit EditorPartWatches(std::array<EditorRevisionWatch, PartCount> watches) : watches_(std::move(watches)) {}

    [[nodiscard]] bool Moved(const Part part, const EditorRevisions &revisions, const std::uint64_t texts,
                             const float width)
    {
        const auto index = static_cast<std::size_t>(part);
        if (!watches_[index].Moved(revisions, texts, width))
            return false;
        ++redraws_[index];
        return true;
    }
    // Every part shows again.
    void Forget() noexcept
    {
        for (EditorRevisionWatch &watch : watches_)
            watch.Forget();
    }
    [[nodiscard]] std::size_t Redraws(const Part part) const noexcept
    {
        return redraws_[static_cast<std::size_t>(part)];
    }

  private:
    std::array<EditorRevisionWatch, PartCount> watches_;
    std::array<std::size_t, PartCount> redraws_{};
};
