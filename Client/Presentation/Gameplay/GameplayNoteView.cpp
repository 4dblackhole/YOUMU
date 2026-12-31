#include "GameplayNoteView.h"
#include "Presentation/ModePresentation.h"
#include "Presentation/SkinVisualComponent.h"
#include "GameplaySupport.h"
#include "NoteLooks/NoteLooks.h"
#include "Presentation/UiFonts.h"
#include "ScreenMarkThinning.h"

#include <array>
#include <format>
#include <limits>
#include <optional>

using namespace PhantomCore;

namespace
{
    constexpr std::wstring_view NoteImageKeys[]{L"note",
                                                L"noteoverlay",
                                                L"bignote",
                                                L"bigcircleoverlay",
                                                L"LNBody",
                                                L"LNBodyOverlay",
                                                L"LNTail",
                                                L"LNTailOverlay",
                                                L"BigLNBody",
                                                L"BigLNBodyOverlay",
                                                L"BigLNTail",
                                                L"BigLNTailOverlay",
                                                L"TickMarker",
                                                L"BuzzTickDiamond",
                                                L"MeasureLine",
                                                L"Balloon",
                                                L"DengDeng",
                                                L"BalloonProcessing",
                                                L"DengDengProcessing",
                                                L"Hud.HitCountBadge"};

    // Centre of the processing art: 144 below the gear's bottom edge, which is the screen centre.
    constexpr Point FocusArtCentre{0.0F, -144.0F};

    // Remaining-hit badge: navy block, gold mark, white slanted number. The focus badge hangs
    // 14 under the processing art; the roll badge sits right of the judgement circle on the lane top.
    struct BadgeStyle
    {
        float height, fontSize, minimumWidth, digitWidth, padding, leftInset, rightInset;
    };
    constexpr BadgeStyle FocusBadge{60.0F, 48.0F, 84.0F, 26.0F, 44.0F, 18.0F, 26.0F};
    constexpr BadgeStyle RollBadge{38.0F, 30.0F, 60.0F, 17.0F, 36.0F, 4.0F, 10.0F};
    constexpr float FocusBadgeTop = FocusArtCentre.y - 120.0F + 14.0F;
    constexpr float RollBadgeOffset = 52.0F, RollBadgeTopInset = 2.0F;
    // PERF-01: ticks of one note closer than this on screen overlap into one band; one
    // sprite per band keeps the shape (user-confirmed 2 screen pixels).
    constexpr float MinimumTickScreenDistance = 2.0F;
}

void GameplayNoteView::AppendImagePaths(const SkinSetSelection &skin, std::vector<std::filesystem::path> &paths)
{
    for (const auto file : NoteImageKeys)
        paths.push_back(InGameSkinAssetPath(skin, file));
}

void GameplayNoteView::Initialize(ScreenVisual2DManager &visuals, Visual2DCanvas &canvas, Visual2DNode &hudRoot,
                                  Visual2DNode &laneRoot)
{
    canvas_ = canvas;
    hudRoot_ = hudRoot;
    laneRoot_ = laneRoot;
    // Note order is local to this layer, above the key beam and judgement circle.
    noteRoot_ = laneRoot.CreateChild("Lane.Notes");
    noteRoot_->SetZIndex(4);
    visuals_ = visuals;
    noteImages_.clear();
    for (const auto file : NoteImageKeys)
        static_cast<void>(NoteImage(file));
    const auto normalSize = ScaledImageSize(visuals, NoteImage(L"note"));
    pixelsPerWholeNote_ = normalSize.width * 16.0F * SixteenthSpacingInHeadDiameters;
    for (const auto file : {L"note", L"bignote", L"Balloon", L"DengDeng"})
        largestHeadRadius_ = std::max(largestHeadRadius_, ScaledImageSize(visuals, NoteImage(file)).width * .5F);
    ResolveNoteArt(visuals);
    // A skin's line may be thicker than a head: it too starts wholly beyond the lane's end.
    largestHeadRadius_ = std::max(largestHeadRadius_, art_.measureLine.size.height * .5F);
}

void GameplayNoteView::Bind(const PlaySession &session)
{
    RemoveNoteVisuals();
    completionEffects_.clear();
    session_ = &session;
    // The projection of an earlier session goes first: Bind only adds this one's notes.
    visibility_.Reset();
    visibility_.Bind(session.Gear());
    UpdateTravelLayout();
}

void GameplayNoteView::ResolveNoteArt(const ScreenVisual2DManager &visuals)
{
    const auto sprite = [&](const std::wstring_view file)
    {
        const auto image = NoteImage(file);
        return NoteSprite{image, ScaledImageSize(visuals, image)};
    };
    art_.note.head = sprite(L"note");
    art_.note.overlay = NoteImage(L"noteoverlay");
    art_.bigNote.head = sprite(L"bignote");
    art_.bigNote.overlay = NoteImage(L"bigcircleoverlay");
    art_.parts.body = sprite(L"LNBody");
    art_.parts.bodyOverlay = NoteImage(L"LNBodyOverlay");
    art_.parts.tail = sprite(L"LNTail");
    art_.parts.tailOverlay = NoteImage(L"LNTailOverlay");
    art_.bigParts.body = sprite(L"BigLNBody");
    art_.bigParts.bodyOverlay = NoteImage(L"BigLNBodyOverlay");
    art_.bigParts.tail = sprite(L"BigLNTail");
    art_.bigParts.tailOverlay = NoteImage(L"BigLNTailOverlay");
    art_.tick = sprite(L"TickMarker");
    art_.buzzTick = sprite(L"BuzzTickDiamond");
    art_.balloon.head = sprite(L"Balloon");
    art_.dengDeng.head = sprite(L"DengDeng");
    art_.balloon.processing = sprite(L"BalloonProcessing");
    art_.dengDeng.processing = sprite(L"DengDengProcessing");
    art_.counter = sprite(L"Hud.HitCountBadge");
    art_.measureLine = sprite(L"MeasureLine");
}

void GameplayNoteView::Unbind() noexcept
{
    RemoveNoteVisuals();
    completionEffects_.clear();
    for (auto &line : measureLineVisuals_)
        line.node->SetVisible(false);
    visibility_.Reset();
    session_ = nullptr;
}

void GameplayNoteView::SetLaneLayout(const float laneWidth, const float judgementLocalY, const Rect laneOnHud,
                                     const float pixelScale)
{
    laneWidth_ = laneWidth;
    judgementLocalY_ = judgementLocalY;
    laneOnHud_ = laneOnHud;
    pixelScale_ = pixelScale;
    UpdateTravelLayout();
}

RhythmTime GameplayNoteView::InitialTimelineTime() const
{
    return visibility_.InitialTimelineTime(*session_);
}

void GameplayNoteView::Shutdown() noexcept
{
    // The HUD nodes are not under the lane: they go here, so a Canvas that stays (the editor's Preview) keeps none.
    // The rest goes with the lane, whose owner removes it.
    RemoveNoteVisuals();
    visibility_.Reset();
    art_ = {};
    presentationGeneration_ = 0;
    presentedNoteIds_.clear();
    completionEffects_.clear();
    measureLineVisuals_.clear();
    largestHeadRadius_ = 0.0F;
    noteTravelDistance_ = 1.0F;
    pixelsPerWholeNote_ = 1.0F;
    noteRoot_.Reset();
    hudRoot_.Reset();
    laneRoot_.Reset();
    canvas_.Reset();
    session_ = nullptr;
    visuals_.Reset();
}

void GameplayNoteView::ApplyFeedback(const GameplayNoteFeedback &feedback)
{
    // A completed focus note keeps its burst/processing effect visible for
    // FocusSuccessDuration even after the note itself leaves the lane.
    for (const NoteEvent &event : feedback.result.events)
    {
        if (event.type != NoteEventType::Completed)
            continue;
        if (!noteVisuals_.contains(event.noteId))
            if (const auto *model = visibility_.Find(event.noteId))
                CreateNoteVisual(*model);
        const auto visual = noteVisuals_.find(event.noteId);
        if (visual != noteVisuals_.end() && visual->second.focus != nullptr)
            completionEffects_[event.noteId] = event.eventTime;
    }
}

float GameplayNoteView::TravelPixelsAt(RhythmTime target, RhythmTime current, float multiplier) const
{
    return static_cast<float>(session_->ScrollDistance(target, current) * session_->Timing().baseBpm /
                              240'000'000.0L * pixelsPerWholeNote_ * multiplier * overallSpeed_);
}

Point GameplayNoteView::LaneObjectPosition(const RhythmTime target, const RhythmTime current,
                                           const float multiplier) const
{
    // Notes and measure lines are centred lane objects on the same time axis.
    // Scroll speed integrates the shared distance; note speed scales it per object; Overall speed scales it all.
    return {laneWidth_ * 0.5F, judgementLocalY_ + TravelPixelsAt(target, current, multiplier)};
}

void GameplayNoteView::UpdateTravelLayout()
{
    if (laneRoot_ == nullptr || session_ == nullptr)
        return;

    float largestHeadRadius = largestHeadRadius_;
    for (const auto &[id, layers] : noteVisuals_)
    {
        static_cast<void>(id);
        largestHeadRadius = std::max(largestHeadRadius, layers.diameter * 0.5F);
    }
    // The local +Y lane end meets the screen edge after the mode's lane
    // rotation. Keep the entire largest head beyond that edge at spawn time.
    noteTravelDistance_ = std::max(laneRoot_->NodeSize().height - judgementLocalY_ + largestHeadRadius + 1.0F, 1.0F);
    visibility_.Rebuild(*session_, pixelsPerWholeNote_, noteTravelDistance_);

    // Ticks retain their chart spacing when the window width changes.
    for (const auto &lane : session_->Gear().Lanes())
    {
        for (const auto &note : lane.Notes())
        {
            const auto found = noteVisuals_.find(note.Id());
            if (found == noteVisuals_.end())
                continue;
            const NoteVisualLayers &layers = found->second;
            const auto *presentation = session_->FindNotePresentation(note.Id());
            const float speed = presentation == nullptr ? 1.0F : static_cast<float>(presentation->scrollMultiplier);
            for (const TimedVisual &tick : layers.ticks)
            {
                const auto bounds = tick.node->Bounds();
                const float offset = TravelPixelsAt(tick.timing, layers.timing, speed);
                tick.node->SetBounds({(layers.diameter - bounds.width) * 0.5F,
                                      layers.diameter * 0.5F + offset - bounds.height * 0.5F, bounds.width,
                                      bounds.height});
            }
        }
    }
}

void GameplayNoteView::UpdateMeasureLines(RhythmTime time, bool enabled)
{
    for (auto &visual : measureLineVisuals_)
        visual.node->SetVisible(false);
    if (!enabled)
        return;
    const auto &lines = session_->MeasureLines();
    std::size_t used = 0;
    const auto distance = session_->ScrollDistance(time, {});
    visibility_.VisitMeasureLines(distance,
                                  [&](std::size_t index)
                                  {
                                      const auto it = lines.begin() + static_cast<std::ptrdiff_t>(index);
                                      const auto position =
                                          LaneObjectPosition(it->timing, time, static_cast<float>(it->scrollMultiplier));
                                      if (position.y > judgementLocalY_ + noteTravelDistance_ ||
                                          position.y < judgementLocalY_ - noteTravelDistance_)
                                          return;
                                      if (used == measureLineVisuals_.size())
                                      {
                                          auto &line = CreateSprite(*laneRoot_, {}, art_.measureLine.image,
                                                                    "Lane.MeasureLine");
                                          line.SetPivot({0.5F, 0.5F});
                                          line.SetZIndex(1);
                                          measureLineVisuals_.push_back({{}, Borrowed<Visual2DNode>(line)});
                                      }
                                      auto &visual = measureLineVisuals_[used++];
                                      visual.timing = it->timing;
                                      visual.node->SetVisible(true);
                                      // The picture lies across the lane, and its own height is the line's thickness.
                                      visual.node->SetSize({laneWidth_, art_.measureLine.size.height});
                                      visual.node->SetPosition(position);
                                  });
}

void GameplayNoteView::UpdateTickVisuals(NoteVisualLayers &layers, const NotePresentationInfo &presentation,
                                         RhythmTime time, RhythmTime anchor, std::size_t processedTicks)
{
    std::size_t used = 0;
    const auto &ticks = presentation.tickTimes;
    const float speed = static_cast<float>(presentation.scrollMultiplier);
    // Bands start at the note's own time, so the anchor's distance from it shifts every offset.
    ScreenMarkThinning thinning(MinimumTickScreenDistance, pixelScale_);
    const float bandOrigin = TravelPixelsAt(anchor, layers.timing, speed);
    const auto first = ticks.begin() + static_cast<std::ptrdiff_t>(std::min(processedTicks, ticks.size()));
    const long double distance = session_->ScrollDistance(time, {});
    const long double scale =
        session_->Timing().baseBpm / 240'000'000.0L * pixelsPerWholeNote_ * speed * overallSpeed_;
    const auto cumulative = [this](auto tick) { return session_->ScrollDistance(tick, {}); };
    const auto last = std::ranges::upper_bound(
        first, ticks.end(),
        distance + (laneRoot_->NodeSize().height + layers.tickSize.height - judgementLocalY_) / scale, {}, cumulative);
    for (auto it = std::ranges::lower_bound(first, last, distance - (judgementLocalY_ + layers.tickSize.height) / scale,
                                            {}, cumulative);
         it != last; ++it)
    {
        if (*it <= layers.timing)
            continue;
        const float y = LaneObjectPosition(*it, time, speed).y;
        if (y < 0 || y > laneRoot_->NodeSize().height + layers.tickSize.height)
            continue;
        const float offset = TravelPixelsAt(*it, anchor, speed);
        if (!thinning.Admit(bandOrigin + offset))
            continue;
        if (used == layers.ticks.size())
        {
            auto &node = CreateSprite(*layers.root, {}, layers.tickImage, "LongNote.Tick");
            node.SetZIndex(4);
            layers.ticks.push_back({{}, Borrowed<Visual2DNode>(node)});
        }
        auto &visual = layers.ticks[used++];
        visual.timing = *it;
        visual.node->SetVisible(true);
        visual.node->SetBounds({(layers.diameter - layers.tickSize.width) * .5F,
            layers.diameter * .5F - layers.tickSize.height * .5F + offset,
            layers.tickSize.width, layers.tickSize.height});
    }
    for (; used < layers.ticks.size(); ++used)
        layers.ticks[used].node->SetVisible(false);
}

ImageHandle GameplayNoteView::NoteImage(std::wstring_view file)
{
    const auto found = noteImages_.find(file);
    if (found != noteImages_.end())
        return found->second.Get();
    auto lease = LeaseSkinImage(*visuals_, *skin_, InGameSkinAssetPath(*skin_, file));
    const auto image = lease.Get();
    noteImages_.emplace(file, std::move(lease));
    return image;
}

void GameplayNoteView::CreateNoteVisual(const INote &note)
{
    const NotePresentationInfo *presentation = session_->FindNotePresentation(note.Id());
    const NoteVisualKind visualKind = presentation == nullptr ? NoteVisualKind::Don : presentation->visualKind;
    const INoteLook &look = NoteLookFor(visualKind);
    const float diameter = look.Head(art_).size.width;

    NoteVisualLayers layers;
    layers.focus = look.Focus();
    // Notes come and go all through a play: their node names (here and in NoteParts) fit
    // the string's own buffer up to 99,999 notes, so a name allocates nothing.
    layers.root = Borrowed<Visual2DNode>(noteRoot_->CreateChild(std::format("Lane.Note.{}", note.Id())));
    layers.root->SetPivot({0.5F, 0.5F});
    layers.root->SetSize({diameter, diameter});
    layers.root->SetPosition({laneWidth_ * 0.5F, judgementLocalY_});
    layers.root->SetVisible(false);
    layers.visualKind = visualKind;
    layers.diameter = diameter;
    layers.timing = note.Timing();
    const bool hasEndTime = presentation != nullptr && presentation->endTime.has_value();
    if (hasEndTime)
        layers.endTime = *presentation->endTime;

    // Long-note parts first, then the head, then the HUD-level focus art and badge.
    look.CreateParts(layers, {.art = art_,
                              .hudRoot = hudRoot_,
                              .fonts = fonts_,
                              .ambientColor = NoteColor(session_->InputLayout().modeId, visualKind),
                              .id = note.Id(),
                              .hasEndTime = hasEndTime,
                              .hasProgress = note.Progress().has_value()});
    noteVisuals_.emplace(note.Id(), std::move(layers));
}

void GameplayNoteView::ShowNoteLook(NoteVisualLayers &layers, const NoteVisualKind kind)
{
    if (layers.visualKind == kind)
        return;
    layers.visualKind = kind;
    NoteLookFor(kind).ShowHead(layers, art_, NoteColor(session_->InputLayout().modeId, kind));
}

void GameplayNoteView::HideTransientNoteVisuals()
{
    for (const NoteId id : presentedNoteIds_)
    {
        const auto visual = noteVisuals_.find(id);
        if (visual == noteVisuals_.end())
            continue;
        NoteVisualLayers &layers = visual->second;
        layers.root->SetVisible(false);
        for (auto *node : {layers.processing.Get(), layers.counter.Get()})
            if (node != nullptr)
                node->SetVisible(false);
    }
    presentedNoteIds_.clear();
}

void GameplayNoteView::Update(const RhythmTime time, AutomationPlayback &automation)
{
    if (!visibility_.Matches(session_->PresentationRevision()))
        visibility_.Rebuild(*session_, pixelsPerWholeNote_, noteTravelDistance_);
    bool showMeasureLines = true;
    overallSpeed_ = 1;
    for (const auto &value : automation.Evaluate(time))
    {
        if (value.type == EffectCommandType::MeasureLineVisible)
            showMeasureLines = value.value >= 0.5;
        if (value.type == EffectCommandType::OverallSpeed)
            overallSpeed_ = value.value;
    }
    const auto distance = session_->ScrollDistance(time, {});
    const auto visibleNotes = visibility_.VisibleNotes(distance, time, MissedTravelDuration);
    // Later notes draw below earlier ones. No chart holds int-max notes, which would not fit in memory.
    int noteZIndex = static_cast<int>(
        std::min(visibleNotes.size(), static_cast<std::size_t>(std::numeric_limits<int>::max())));
    ++presentationGeneration_;
    HideTransientNoteVisuals();
    UpdateMeasureLines(time, showMeasureLines);
    bool focusClaimed{};
    for (const auto *model : visibleNotes)
        UpdateNote(*model, time, --noteZIndex, focusClaimed);
    PresentCompletionEffect(time);
    RemoveUnusedNoteVisuals();
}

void GameplayNoteView::UpdateNote(const INote &model, const RhythmTime time, const int zIndex, bool &focusClaimed)
{
    const ScrollNoteSnapshot note{.noteId = model.Id(),
                                  .timing = model.Timing(),
                                  .expireTime = model.ExpireTime(),
                                  .state = model.State(),
                                  .progress = model.Progress(),
                                  .processedTicks = model.ProcessedTickCount()};
    auto found = noteVisuals_.find(note.noteId);
    if (found == noteVisuals_.end())
    {
        CreateNoteVisual(model);
        found = noteVisuals_.find(note.noteId);
    }
    NoteVisualLayers &layers = found->second;
    // Reassign after visibility changes or backward seeks: creation order is
    // not chronological when note speeds differ.
    layers.root->SetZIndex(zIndex);
    presentedNoteIds_.push_back(note.noteId);
    layers.presentedGeneration = presentationGeneration_;
    const NotePresentationInfo *presentation = session_->FindNotePresentation(note.noteId);
    // Read from the note's state each frame, so a rewind, a retry or a replay seek shows the right look too.
    if (presentation != nullptr)
        ShowNoteLook(layers, presentation->VisualNow(model));
    const IFocusNoteLook *const focus = layers.focus;
    const bool focusNote = focus != nullptr;
    auto targetTime = layers.timing;
    const bool missed = note.state == NoteState::Missed;
    const bool completed = note.state == NoteState::Completed;
    const bool unfinished = !missed && !completed;
    const bool countingStarted = layers.counter != nullptr && unfinished && time >= note.timing;
    const bool countingHits = countingStarted && note.progress.has_value() && note.progress->accepted > 0;
    const bool processing = focusNote && countingHits;
    // A focus note stays on the judgement point while it is being hit, and a
    // missed one leaves from its expiry time.
    if (focusNote && time >= note.timing && !missed)
        targetTime = time;
    else if (focusNote && missed)
        targetTime = note.expireTime;
    const float speed = presentation != nullptr ? static_cast<float>(presentation->scrollMultiplier) : 1.0F;
    const auto position = LaneObjectPosition(targetTime, time, speed);
    layers.root->SetPosition(position);
    const bool focusVisible = !completed && (!processing || missed);
    // A tick roll completes as soon as its last tick is settled, and a filled roll once the next note is within GOOD.
    // Both can be before the tail; they are still drawn up to it.
    const auto kind = model.Accuracy().target.kind;
    const bool roll = kind == NoteAccuracyKind::Ticks || kind == NoteAccuracyKind::HitCount;
    const bool settledRollShown = completed && roll && time < layers.endTime;
    const bool laneVisible = (!completed || settledRollShown) && !missed;
    const bool showLaneHead = focusNote ? focusVisible : laneVisible;
    layers.root->SetVisible(showLaneHead);

    // Only the earliest note being hit shows its counter or processing effect.
    if (countingHits && !focusClaimed)
    {
        if (focus != nullptr)
            PresentFocusNoteProcessing(layers, *focus, *note.progress, time);
        else
            PresentHitCounter(layers, *note.progress, false);
        focusClaimed = true;
    }

    const bool hasLongNoteParts = layers.body != nullptr && layers.tail != nullptr;
    if (presentation != nullptr && presentation->endTime && hasLongNoteParts)
        UpdateLongNoteParts(layers, *presentation, time, targetTime, position.y, speed, note.processedTicks);
}

void GameplayNoteView::UpdateLongNoteParts(NoteVisualLayers &layers, const NotePresentationInfo &presentation,
                                           const RhythmTime time, const RhythmTime anchor, const float localY,
                                           const float speed, const std::size_t processedTicks)
{
    UpdateTickVisuals(layers, presentation, time, anchor, processedTicks);
    const float tailTravel = std::clamp(TravelPixelsAt(layers.endTime, time, speed), -0.05F * noteTravelDistance_,
                                        1.65F * noteTravelDistance_);
    const float tailLocalY = judgementLocalY_ + tailTravel;
    const float length = std::max(tailLocalY - localY, 1.0F);
    const float bodyX = (layers.diameter - layers.bodyWidth) * 0.5F;
    layers.body->SetBounds({bodyX, layers.diameter * 0.5F, layers.bodyWidth, length});
    if (layers.bodyOverlay != nullptr)
        layers.bodyOverlay->SetBounds({bodyX, layers.diameter * 0.5F, layers.bodyWidth, length});
    const float tailX = (layers.diameter - layers.tailWidth) * 0.5F;
    layers.tail->SetSize({layers.tailWidth, layers.tailHeight});
    layers.tail->SetPosition({tailX + layers.tailWidth * 0.5F, length + layers.tailHeight * 0.5F});
    if (layers.tailOverlay != nullptr)
    {
        layers.tailOverlay->SetSize({layers.tailWidth, layers.tailHeight});
        layers.tailOverlay->SetPosition({tailX + layers.tailWidth * 0.5F, length + layers.tailHeight * 0.5F});
    }
}

void GameplayNoteView::PresentHitCounter(NoteVisualLayers &layers, const NoteProgress &progress, const bool focus)
{
    if (canvas_ == nullptr || laneRoot_ == nullptr)
        return;
    if (layers.counter == nullptr || layers.counterText == nullptr)
        return;

    const std::size_t remaining = progress.required > progress.accepted ? progress.required - progress.accepted : 0;
    const auto text = std::to_wstring(remaining);
    const BadgeStyle &style = focus ? FocusBadge : RollBadge;
    // The block widens with the digits instead of squeezing a long count.
    const float width =
        std::max(style.minimumWidth, static_cast<float>(text.size()) * style.digitWidth + style.padding);
    Point origin{-width * 0.5F, FocusBadgeTop - style.height};
    if (!focus)
    {
        // The lane is rotated, so its local judgement offset runs along the screen's x axis.
        const Rect &lane = laneOnHud_;
        origin = {lane.x + judgementLocalY_ + RollBadgeOffset, lane.y + lane.height - RollBadgeTopInset - style.height};
    }
    layers.counter->SetBounds({origin.x, origin.y, width, style.height});
    layers.counter->SetVisible(true);
    const float lineHeight = style.fontSize * 1.2F;
    layers.counterText->SetBounds({style.leftInset, (style.height - lineHeight) * 0.5F,
                                   width - style.leftInset - style.rightInset, lineHeight});
    auto &label = RequireComponent<TextVisualComponent>(*layers.counterText);
    label.SetFontSize(style.fontSize);
    label.SetText(text);
}

void GameplayNoteView::PresentFocusArt(Visual2DNode &node, const NoteVisualLayers &layers,
                                       const IFocusNoteLook &focus, const float scale, const RhythmTime time,
                                       const float alpha)
{
    node.SetSize({layers.processingSize.width * scale, layers.processingSize.height * scale});
    node.SetPosition(FocusArtCentre);
    const float turns = focus.Turns(time);
    node.Transform().SetRotationRollPitchYaw(0.0F, 0.0F, -std::fmod(turns * TwoPi, TwoPi));
    RequireComponent<SpriteVisualComponent>(node).SetTint({1.0F, 1.0F, 1.0F, alpha});
    node.SetVisible(true);
}

void GameplayNoteView::PresentFocusNoteProcessing(NoteVisualLayers &layers, const IFocusNoteLook &focus,
                                                  const NoteProgress &progress, const RhythmTime time)
{
    if (canvas_ == nullptr || layers.processing == nullptr || progress.required == 0)
        return;

    const float completion =
        std::clamp(static_cast<float>(progress.accepted) / static_cast<float>(progress.required), 0.0F, 1.0F);
    PresentFocusArt(*layers.processing, layers, focus, focus.HitScale(completion), time, 1.0F);
    PresentHitCounter(layers, progress, true);
}

void GameplayNoteView::PresentCompletionEffect(const RhythmTime time)
{
    auto selected = completionEffects_.end();
    for (auto effect = completionEffects_.begin(); effect != completionEffects_.end();)
    {
        const auto elapsed = time - effect->second;
        if (elapsed >= FocusSuccessDuration)
        {
            effect = completionEffects_.erase(effect);
            continue;
        }
        const bool started = elapsed >= RhythmDuration::zero();
        if (started && (selected == completionEffects_.end() || effect->second > selected->second))
            selected = effect;
        ++effect;
    }
    if (selected == completionEffects_.end() || canvas_ == nullptr)
        return;

    const auto visual = noteVisuals_.find(selected->first);
    if (visual == noteVisuals_.end())
        return;
    const NoteVisualLayers &layers = visual->second;
    if (layers.processing == nullptr || layers.focus == nullptr)
        return;
    presentedNoteIds_.push_back(selected->first);
    const float progress = std::clamp(static_cast<float>((time - selected->second).count()) /
                                          static_cast<float>(FocusSuccessDuration.count()),
                                      0.0F, 1.0F);
    // A finished balloon pops: the same art grows on and fades. DengDeng keeps turning and fades.
    PresentFocusArt(*layers.processing, layers, *layers.focus, layers.focus->FinishScale(progress), time,
                    1.0F - progress);
}

void GameplayNoteView::RemoveUnusedNoteVisuals()
{
    for (auto it = noteVisuals_.begin(); it != noteVisuals_.end();)
    {
        if (it->second.presentedGeneration == presentationGeneration_ || completionEffects_.contains(it->first))
        {
            ++it;
            continue;
        }
        // Model IDs/images stay cached, so seeking backward can recreate visuals.
        it = RemoveNoteVisual(it);
    }
}

void GameplayNoteView::RemoveNoteVisuals() noexcept
{
    presentedNoteIds_.clear();
    while (!noteVisuals_.empty())
        static_cast<void>(RemoveNoteVisual(noteVisuals_.begin()));
}

std::unordered_map<NoteId, NoteVisualLayers>::iterator GameplayNoteView::RemoveNoteVisual(
    const std::unordered_map<NoteId, NoteVisualLayers>::iterator note) noexcept
{
    // Remove independent HUD nodes before the Lane subtree owning long parts. The layers end their borrows (the map
    // entry goes; a copy would keep borrowing) before their nodes go. A note has these three roots, so their ids stay
    // on the stack (notes leave often during play); a root the note does not have has none.
    const NoteVisualLayers &layers = note->second;
    const std::array roots{&layers.processing, &layers.counter, &layers.root};
    std::array<std::optional<NodeId>, roots.size()> ids{};
    for (std::size_t index = 0; index < roots.size(); ++index)
        if (*roots[index])
            ids[index] = (*roots[index])->Id();
    const auto next = noteVisuals_.erase(note);
    if (canvas_ == nullptr)
        return next;
    for (const auto &id : ids)
        if (id)
            static_cast<void>(canvas_->RemoveNode(*id));
    return next;
}
