#include "SongListView.h"
#include "DifficultyHint.h"
#include "SongSelectLayout.h"
#include "SongSelectionText.h"
#include "Presentation/UiKit.h"
#include "Texts/GameScene/MusicSelectScene/MusicSelectTexts.h"
#include "Presentation/DisplayText.h"

#include <cmath>
#include <numbers>

using namespace PhantomCore;

using namespace song_select;

namespace
{
    // The bar runs down the viewport's right edge between the ContentTop margins.
    [[nodiscard]] Rect ScrollbarRail(const Size viewport, const UiTheme &uiTheme) noexcept
    {
        const float thickness = uiTheme.Scrollbar(ScrollAxis::Vertical).thickness;
        return {viewport.width - thickness, layout::ContentTop, thickness,
                std::max(viewport.height - layout::ContentTop * 2.0F, 1.0F)};
    }

    namespace theme = ui_colors::theme;

    constexpr Color TranslucentRow{1.0F, 1.0F, 1.0F, 0.16F};
    constexpr Color CardWhite{1.0F, 1.0F, 1.0F, 0.92F};
    constexpr Color FocusedArtist{0.949F, 0.969F, 1.0F, 1.0F};

    // Height of the selected card: its heading plus one row per difficulty. A song
    // without charts keeps one row for the NO DIFFICULTIES line.
    [[nodiscard]] constexpr float FocusedHeight(const std::size_t difficulties) noexcept
    {
        return layout::DifficultyTop + layout::DifficultyPitch * static_cast<float>(std::max<std::size_t>(difficulties, 1)) +
               layout::FocusedPadding;
    }
    static_assert(FocusedHeight(3) == 172.0F);

    // The now-playing mark: three gold bars before the title rising and falling out of step.
    constexpr float NowPlayingWidth = 13.0F, NowPlayingHeight = 12.0F, NowPlayingRoom = 21.0F;
    constexpr float NowPlayingBar = 3.0F, NowPlayingPitch = 5.0F;
    constexpr double NowPlayingPeriod = 0.8, NowPlayingStagger = 0.27;

    // 30% -> 100% -> 30% of the mark's height every 0.8 s with eased turns.
    [[nodiscard]] float NowPlayingLevel(const double seconds) noexcept
    {
        const double phase = std::fmod(seconds / NowPlayingPeriod, 1.0);
        const double rise = phase < 0.5 ? phase * 2.0 : (1.0 - phase) * 2.0;
        const double eased = 0.5 - 0.5 * std::cos(rise * std::numbers::pi);
        return static_cast<float>(0.3 + 0.7 * eased);
    }

    void LayoutNowPlaying(Visual2DNode &mark, const double seconds)
    {
        float x = 0.0F;
        double ahead = 0.0;
        // Bars stand on the mark's bottom edge.
        for (const auto &bar : mark.Children())
        {
            bar->SetBounds({x, 0.0F, NowPlayingBar, NowPlayingHeight * NowPlayingLevel(seconds + ahead)});
            x += NowPlayingPitch;
            ahead += NowPlayingStagger;
        }
    }

    Visual2DNode &CreateNowPlaying(Visual2DNode &card, const float left)
    {
        auto &mark = card.CreateChild("NowPlaying");
        mark.SetBounds(TopLeft({left, 15.0F, NowPlayingWidth, NowPlayingHeight}, card.NodeSize().height));
        for (int bar = 0; bar < 3; ++bar)
            RequireComponent<SpriteVisualComponent>(CreateSprite(mark, {}, {}, "Bar"))
                .SetStyle(VisualStyle{theme::Sun, theme::Sun, theme::Sun, theme::Sun});
        LayoutNowPlaying(mark, 0.0);
        mark.AddComponent<AnimatorComponent>([clock = 0.0](Visual2DNode &node, const double elapsed) mutable {
            clock += elapsed;
            LayoutNowPlaying(node, clock);
        });
        mark.SetVisible(false);
        return mark;
    }

    // The number at the right of a difficulty button.
    [[nodiscard]] Visual2DNode *LevelOf(const Visual2DNode &button) noexcept
    {
        for (const auto &child : button.Children())
            if (child->Name() == "Level")
                return child.get();
        return nullptr;
    }

    void StyleDifficulty(Visual2DNode &button, ScreenVisual2DManager &visuals, const SkinSetSelection &skin,
                         const bool selected)
    {
        ApplySkinPart(button, visuals, skin, selected ? "DifficultySelected" : "Difficulty",
                      selected ? PureWhite : TranslucentRow);
        const Color color = selected ? theme::Brand : PureWhite;
        RequireComponent<TextVisualComponent>(button).SetTextColor(color);
        if (auto *const level = LevelOf(button))
            RequireComponent<TextVisualComponent>(*level).SetTextColor(color);
    }
} // namespace

void SongListView::Attach(Visual2DCanvas &canvas, Visual2DInputRouter &router, Visual2DNode &viewport)
{
    canvas_ = canvas;
    router_ = Borrowed<Visual2DInputRouter>(router);
    viewport_ = viewport;
    content_ = ui_kit::View(viewport).Content();
    content_->SetName("SongContent");
    scrollbar_ = ui_kit::Scrollbar(*theme_, viewport, ScrollbarRail(viewport.NodeSize(), *theme_)).Id();
    UpdateScrollRange();
}

void SongListView::SetLayout()
{
    if (viewport_ == nullptr)
        return;
    if (auto *bar = scrollbar_ ? canvas_->FindNode(*scrollbar_) : nullptr)
        bar->SetBounds(ScrollbarRail(viewport_->NodeSize(), *theme_));
    UpdateScrollRange();
    FollowScroll();
}

void SongListView::Shutdown() noexcept
{
    cards_.clear();
    rows_.clear();
    emptyLine_.reset();
    scrollbar_.reset();
    content_.Reset();
    viewport_.Reset();
    router_.Reset();
    // MusicSelectView destroys its tooltip right after this.
    tooltip_.Reset();
    canvas_.Reset();
    firstVisibleRow_ = lastVisibleRow_ = 0;
    cardsDirty_ = true;
}

void SongListView::Rebuild()
{
    if (!content_ || !canvas_)
        return;
    rows_.clear();
    rows_.reserve(selection_.VisibleSongs().size());
    float top = layout::ContentTop;
    for (std::size_t position = 0; position < selection_.VisibleSongs().size(); ++position)
    {
        const auto index = selection_.VisibleSongs()[position];
        const bool focused = position == selection_.FocusedPosition();
        const float height = focused ? FocusedHeight(selection_.VisiblePatternCount(index)) : layout::SongHeight;
        rows_.push_back({index, top, height, {}, {}, {}, position});
        top += height + (layout::SongPitch - layout::SongHeight);
    }
    contentHeight_ = rows_.empty() ? VisibleBottom()
                                   : top - (layout::SongPitch - layout::SongHeight) + layout::ContentTop;
    const auto *const focusedSong = selection_.FocusedSong();
    focusedSong_ = focusedSong != nullptr ? focusedSong->metadataPath : std::filesystem::path{};
    cardsDirty_ = true;
    EnsureFocusedVisible();
}

void SongListView::RebuildInPlace(const Unfocused away)
{
    // The cards still show the list before; a new catalog numbers its songs anew, so they are found by path.
    const auto focusedBefore = focusedSong_;
    const float offset = ScrollOffset();
    const auto kept = CardToKeep(away);
    Rebuild();
    auto *const view = View();
    // Another song took the focus (the filter let the old one go): Rebuild has scrolled to it.
    if (view == nullptr || focusedSong_ != focusedBefore)
        return;
    const auto top = kept ? RowTop(kept->song) : std::nullopt;
    static_cast<void>(view->SetOffset(top ? offset + *top - kept->top : offset));
    FollowScroll();
}

std::optional<SongListView::KeptCard> SongListView::CardToKeep(const Unfocused away) const
{
    const float begin = ScrollOffset(), end = begin + VisibleBottom();
    const SongCard *first = nullptr;
    for (const auto &card : cards_)
    {
        if (card.top + card.height <= begin || card.top >= end)
            continue;
        if (card.song == focusedSong_)
            return KeptCard{card.song, card.top};
        // A card cut off at the top does not count: a song that comes in under it would push down all that is read.
        const bool whole = card.top >= begin;
        if (whole && (first == nullptr || card.top < first->top))
            first = &card;
    }
    if (away == Unfocused::Position || first == nullptr)
        return std::nullopt;
    return KeptCard{first->song, first->top};
}

std::optional<float> SongListView::RowTop(const std::filesystem::path &song) const
{
    const auto index = selection_.CatalogIndexOf(song);
    const auto row = std::ranges::find(rows_, index, [](const SongCard &listed) { return std::optional{listed.catalogIndex}; });
    return row != rows_.end() ? std::optional{row->top} : std::nullopt;
}

void SongListView::RefreshDifficulties()
{
    if (!canvas_)
        return;
    const auto &songs = selection_.Catalog().songs;
    for (const auto &card : cards_)
        for (const auto &[id, index] : card.difficulties)
        {
            const auto *const button = canvas_->FindNode(id);
            auto *const level = button != nullptr ? LevelOf(*button) : nullptr;
            const bool listed = card.catalogIndex < songs.size() && index < songs[card.catalogIndex].patterns.size();
            if (level == nullptr || !listed)
                continue;
            const auto &pattern = songs[card.catalogIndex].patterns[index];
            RequireComponent<TextVisualComponent>(*level).SetText(display_text::Difficulty(pattern.calculatedDifficulty));
            if (tooltip_ != nullptr)
                tooltip_->SetLine(*level, DifficultyHint(pattern, *texts_));
        }
}

void SongListView::UpdateVisibleCards()
{
    if (!content_ || !canvas_)
        return;
    const float begin = layout::ContentTop + ScrollOffset() - layout::SongPitch;
    const float end = VisibleBottom() + ScrollOffset() + layout::SongPitch;
    const auto first =
        std::ranges::lower_bound(rows_, begin, {}, [](const SongCard &row) { return row.top + row.height; });
    const auto last = std::ranges::upper_bound(first, rows_.end(), end, {}, &SongCard::top);
    const auto firstIndex = static_cast<std::size_t>(first - rows_.begin());
    const auto lastIndex = static_cast<std::size_t>(last - rows_.begin());
    const float height = content_->NodeSize().height;
    const bool remakes = cardsDirty_ || height != cardsHeight_;
    if (!remakes && firstIndex == firstVisibleRow_ && lastIndex == lastVisibleRow_)
        return;
    // The router finds the replaced cards again by id in its next hit test; a drag of the bar (not a card) goes on.
    if (remakes)
    {
        RemoveAllCards();
        if (addsDifficulties_)
            plusIcon_.Refresh(*visuals_, *skin_, Common(*skin_, L"Icons.plus"));
        // An empty catalog shows one line once it has loaded; an empty search, filter or folder shows an empty list.
        if (selection_.Catalog().songs.empty() && !selection_.CatalogLoading())
            emptyLine_ = CreateNumber(theme_->Fonts(), *content_,
                                      {layout::SongLeft, 120.0F, layout::SongWidth, 28.0F},
                                      std::wstring(MusicSelect(*texts_).noDifficulties), 20.0F, 700, theme::Caption,
                                      "NoSongs", TextAlignment::Center, false).Id();
    }
    else
        RemoveCardsOutside(firstIndex, lastIndex);
    for (std::size_t index = firstIndex; index < lastIndex; ++index)
    {
        const bool kept = index >= firstVisibleRow_ && index < lastVisibleRow_;
        if (!kept)
            CreateCard(rows_[index], index == selection_.FocusedPosition());
    }
    firstVisibleRow_ = firstIndex;
    lastVisibleRow_ = lastIndex;
    cardsHeight_ = height;
    cardsDirty_ = false;
    router_->InvalidateHitTest();
}

void SongListView::RemoveCardsOutside(const std::size_t first, const std::size_t last)
{
    for (auto card = cards_.begin(); card != cards_.end();)
    {
        if (card->visiblePosition >= first && card->visiblePosition < last)
        {
            ++card;
            continue;
        }
        ClearHints(*card);
        // The card ends its borrows before its node goes.
        const NodeId id = card->button->Id();
        card = cards_.erase(card);
        static_cast<void>(content_->RemoveChild(id));
    }
}

void SongListView::RemoveAllCards()
{
    RemoveCardsOutside(0, 0);
    if (emptyLine_)
        static_cast<void>(content_->RemoveChild(*std::exchange(emptyLine_, std::nullopt)));
    firstVisibleRow_ = lastVisibleRow_ = 0;
}

void SongListView::CreateCard(const SongCard &row, const bool focused)
{
    const auto &text = MusicSelect(*texts_);
    const auto &song = selection_.Catalog().songs[row.catalogIndex];
    const float height = row.height;
    const float left = focused ? layout::SongLeft - layout::FocusedOutset : layout::SongLeft;
    const float width = focused ? layout::SongWidth + layout::FocusedOutset : layout::SongWidth;
    auto &button = CreateButton(*content_, TopLeft({left, row.top, width, height}, content_->NodeSize().height), L"",
                                std::format("Song.{}", row.visiblePosition));
    ApplySkinPart(button, *visuals_, *skin_, focused ? "SongCardFocused" : "SongCard",
                  focused ? theme::Brand : CardWhite);

    // One line each: the representative title and artist. A card with a + button keeps room for it.
    const float textLeft = focused ? 34.0F : 28.0F;
    const float textWidth = std::max(width - textLeft - (addsDifficulties_ ? 56.0F : 44.0F), 1.0F);
    const auto &texts = selection_.Texts(row.catalogIndex);
    auto &title = CreateCaption(theme_->Fonts(), button, {textLeft, 10.0F, textWidth, 20.0F}, texts.title,
                                focused ? 17.0F : 15.0F,
                                focused ? std::uint16_t{900} : std::uint16_t{800}, focused ? PureWhite : theme::Ink,
                                "Title");
    title.SetClipRect({0.0F, 0.0F, textWidth, 20.0F});
    auto &artist = CreateCaption(theme_->Fonts(), button, {textLeft, 30.0F, textWidth, 18.0F}, texts.artist, 13.0F, 600,
                                 focused ? FocusedArtist : theme::Caption, "Artist");
    artist.SetClipRect({0.0F, 0.0F, textWidth, 18.0F});

    std::vector<std::pair<NodeId, std::size_t>> difficulties;
    if (focused)
    {
        const float rowLeft = layout::DifficultyLeft;
        if (song.patterns.empty())
            static_cast<void>(CreateNumber(theme_->Fonts(), button, {rowLeft, layout::DifficultyTop, layout::DifficultyWidth,
                                                    layout::DifficultyHeight},
                                           std::wstring(text.noDifficulties), 14.0F, 700, PureWhite,
                                           "NoDifficulties", TextAlignment::Leading, false));
        const auto visiblePatterns = selection_.VisiblePatterns(row.catalogIndex);
        for (std::size_t patternRow = 0; patternRow < visiblePatterns.size(); ++patternRow)
        {
            const auto index = visiblePatterns[patternRow];
            auto &difficulty = CreateButton(
                button,
                TopLeft({rowLeft, layout::DifficultyTop + layout::DifficultyPitch * static_cast<float>(patternRow),
                         layout::DifficultyWidth, layout::DifficultyHeight},
                        button.NodeSize().height),
                PatternName(song.patterns[index], selection_.Notation()), std::format("Difficulty.{}", index));
            auto &difficultyText = RequireComponent<TextVisualComponent>(difficulty);
            StyleText(theme_->Fonts(), difficultyText, 13.0F, 800, PureWhite);
            difficultyText.SetContentBounds({20.0F, 0.0F, layout::DifficultyWidth - 20.0F - (layout::DifficultyLevelInset + 48.0F), layout::DifficultyHeight});
            const auto &level = CreateNumber(theme_->Fonts(), difficulty, {layout::DifficultyWidth - layout::DifficultyLevelInset - 48.0F, 0.0F, 48.0F, layout::DifficultyHeight},
                                             display_text::Difficulty(song.patterns[index].calculatedDifficulty), 14.0F,
                                             800, PureWhite, "Level", TextAlignment::Trailing);
            if (tooltip_ != nullptr)
                tooltip_->SetLine(level, DifficultyHint(song.patterns[index], *texts_));
            StyleDifficulty(difficulty, *visuals_, *skin_, index == selection_.PatternIndex());
            difficulties.push_back({difficulty.Id(), index});
        }
    }
    const auto createId = addsDifficulties_ ? CreateDifficultyButton(button, row.visiblePosition, focused) : 0;
    auto *nowPlaying = focused ? &CreateNowPlaying(button, textLeft) : nullptr;
    cards_.push_back({row.catalogIndex, row.top, height, Borrowed<Visual2DNode>(button), Borrowed<Visual2DNode>(title),
                      Borrowed<Visual2DNode>(artist), row.visiblePosition, createId, Borrowed<Visual2DNode>(nowPlaying),
                      textLeft, textWidth, false, false, std::move(difficulties), song.metadataPath});
    ApplyNowPlaying(cards_.back());
}

void SongListView::SetNowPlaying(const bool playing)
{
    if (playing == nowPlaying_)
        return;
    nowPlaying_ = playing;
    for (const auto &card : cards_)
        ApplyNowPlaying(card);
    // The title line moves aside for the mark, away from under the pointer or back.
    if (router_ != nullptr)
        router_->InvalidateHitTest();
}

bool SongListView::IsNowPlayingShown() const noexcept
{
    return std::ranges::any_of(cards_, [](const SongCard &card) {
        return card.nowPlaying != nullptr && card.nowPlaying->IsVisible();
    });
}

void SongListView::ApplyNowPlaying(const SongCard &card) const
{
    if (card.nowPlaying == nullptr)
        return;
    // The mark takes room before the title, which keeps its right edge.
    card.nowPlaying->SetVisible(nowPlaying_);
    const float shift = nowPlaying_ ? NowPlayingRoom : 0.0F;
    const float width = std::max(card.textWidth - shift, 1.0F);
    card.title->SetBounds(TopLeft({card.textLeft + shift, 10.0F, width, 20.0F}, card.button->NodeSize().height));
    card.title->SetClipRect({0.0F, 0.0F, width, 20.0F});
}

void SongListView::RefreshNameHints()
{
    if (tooltip_ == nullptr)
        return;
    const auto &songs = selection_.Catalog().songs;
    for (auto &card : cards_)
    {
        if (card.catalogIndex >= songs.size())
            continue;
        const auto &song = songs[card.catalogIndex];
        HintName(*card.title, song.music.names, song.music.romanizedName, card.titleHinted);
        HintName(*card.artist, song.music.artists, song.music.romanizedArtist, card.artistHinted);
    }
}

void SongListView::HintName(Visual2DNode &line, const std::vector<std::string> &names, const std::string_view romanized,
                            bool &hinted)
{
    // A line hints every name when it has several, or the full one when its line cuts it.
    const auto &text = RequireComponent<TextVisualComponent>(line);
    const auto measured = text.MeasuredSize();
    const auto &clip = line.ClipRect();
    const bool cut = measured.has_value() && clip.has_value() && measured->width > clip->width + 0.5F;
    const bool wanted = cut || NameCount(names, romanized) > 1;
    if (wanted == hinted)
        return;
    hinted = wanted;
    if (!wanted)
    {
        tooltip_->SetLine(line, {});
        return;
    }
    auto all = AllNames(names, romanized);
    tooltip_->SetLine(line, {all.empty() ? std::wstring(text.Text()) : std::move(all)});
}

void SongListView::ClearHints(SongCard &card)
{
    if (tooltip_ == nullptr)
        return;
    for (const auto &[id, pattern] : card.difficulties)
        if (const auto *const button = canvas_->FindNode(id))
            if (const auto *const level = LevelOf(*button))
                tooltip_->Set(*level, {});
    // Only lines that were hinted are registered; the rest need no call.
    if (card.titleHinted)
        tooltip_->Set(*card.title, {});
    if (card.artistHinted)
        tooltip_->Set(*card.artist, {});
    card.titleHinted = card.artistHinted = false;
}

NodeId SongListView::CreateDifficultyButton(Visual2DNode &card, const std::size_t visiblePosition, const bool focused)
{
    constexpr float size = 32.0F;
    auto &button = CreateButton(card, TopLeft({card.NodeSize().width - size - 12.0F, 13.0F, size, size}, card.NodeSize().height),
                                L"", std::format("AddDifficulty.{}", visiblePosition));
    if (focused)
    {
        // The focused card is Brand blue: the + turns white and the hover plate is a light veil, not the white
        // skin plate that would hide a white +.
        VisualStyle style{};
        style.normal = style.disabled = {1.0F, 1.0F, 1.0F, 0.0F};
        style.hovered = {1.0F, 1.0F, 1.0F, 0.25F};
        style.pressed = {1.0F, 1.0F, 1.0F, 0.38F};
        SetSkinBaseStyle(button, style);
        SetCornerRadius(button, 2.0F);
    }
    else
        ApplySkinPart(button, *visuals_, *skin_, "AddDifficulty", PureWhite);
    auto &plus = CreateSprite(button, {(size - 16.0F) * 0.5F, (size - 16.0F) * 0.5F, 16.0F, 16.0F},
                              plusIcon_.Image(), "Icon");
    RequireComponent<SpriteVisualComponent>(plus).SetTint(focused ? PureWhite : theme::BrandText);
    button.SetZIndex(3);
    button.SetEnabled(!selection_.CatalogLoading());
    return button.Id();
}

void SongListView::RefreshPatternSelection()
{
    if (!canvas_)
        return;
    for (const auto &card : cards_)
        for (const auto [id, patternIndex] : card.difficulties)
            if (auto *button = canvas_->FindNode(id))
                StyleDifficulty(*button, *visuals_, *skin_, patternIndex == selection_.PatternIndex());
}

std::optional<SongListView::Click> SongListView::ProcessAction(const Action &action) const
{
    if (action.Type() != ActionType::Clicked)
        return std::nullopt;
    for (const auto &card : cards_)
    {
        if (card.createDifficultyId != 0 && action.source == card.createDifficultyId)
            return CreateDifficultyClicked{card.visiblePosition};
        if (card.button != nullptr && action.source == card.button->Id())
            return SongClicked{card.visiblePosition};
        for (const auto [id, patternIndex] : card.difficulties)
            if (action.source == id)
                return PatternClicked{patternIndex};
    }
    return std::nullopt;
}

std::optional<SongListView::ContextTarget> SongListView::ContextTargetAt(const NodeId hovered) const
{
    if (hovered == 0)
        return std::nullopt;
    for (const auto &card : cards_)
    {
        for (const auto [id, patternIndex] : card.difficulties)
            if (id == hovered)
                return ContextTarget{card.visiblePosition, patternIndex};
        const bool onCard = card.button != nullptr && card.button->Id() == hovered;
        if (onCard || card.createDifficultyId == hovered)
            return ContextTarget{card.visiblePosition, std::nullopt};
    }
    return std::nullopt;
}

float SongListView::VisibleBottom() const noexcept
{
    return viewport_ ? std::max(viewport_->NodeSize().height - layout::ContentTop, layout::ContentTop + 1.0F)
                     : layout::BodyHeight - layout::ViewportTop - layout::ContentTop;
}

// The view scrolls the band below the first ContentTop margin: position 0 shows a row at ContentTop at the top, and
// the last row stops ContentTop above the bottom.
void SongListView::EnsureFocusedVisible()
{
    auto *view = View();
    if (view == nullptr)
        return;
    UpdateScrollRange();
    if (selection_.FocusedPosition() >= rows_.size())
        static_cast<void>(view->SetOffset(0.0F));
    else
    {
        const SongCard &card = rows_[selection_.FocusedPosition()];
        static_cast<void>(view->ScrollToShow(card.top - layout::ContentTop, card.top + card.height - layout::ContentTop));
    }
    FollowScroll();
}

void SongListView::ResetScroll()
{
    if (auto *view = View())
        static_cast<void>(view->SetOffset(0.0F));
}

void SongListView::FollowScroll()
{
    const auto *view = View();
    if (view == nullptr || (!cardsDirty_ && view->Revision() == followedRevision_))
        return;
    UpdateVisibleCards();
    followedRevision_ = view->Revision();
    router_->InvalidateHitTest();
}

void SongListView::UpdateScrollRange()
{
    auto *view = View();
    if (view == nullptr)
        return;
    const float visibleHeight = std::max(VisibleBottom() - layout::ContentTop, 1.0F);
    view->SetViewportLength(visibleHeight);
    view->SetContentLength(std::max(contentHeight_ - layout::ContentTop, visibleHeight));
}

ScrollViewComponent *SongListView::View() const noexcept
{
    return viewport_ != nullptr ? viewport_->GetComponent<ScrollViewComponent>() : nullptr;
}

float SongListView::ScrollOffset() const noexcept
{
    const auto *view = View();
    return view != nullptr ? view->Offset() : 0.0F;
}
