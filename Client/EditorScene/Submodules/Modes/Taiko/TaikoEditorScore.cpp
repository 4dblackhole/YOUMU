#include "../../EditorSupport.h"
#include "../../EditorTimeAxis.h"
#include "App/AssetPaths.h"
#include "Presentation/ModePresentation.h"
#include "Taiko/Submodules/TaikoChartNotes.h"
#include "Taiko/Submodules/TaikoNoteOptions.h"
#include "TaikoEditorLayout.h"
#include "TaikoEditorMode.h"
#include "TaikoEditorNoteLook.h"
#include "TaikoEditorPlacement.h"
#include "TaikoEditorTool.h"
#include "Texts/EditorScene/Taiko/TaikoEditorTexts.h"
#include "Utf8/Utf8.h"
#include <algorithm>
#include <limits>
#include <locale>
#include <sstream>
#include <tuple>
using namespace PhantomCore;

using namespace editor_ui;
using namespace taiko_editor_layout;
using namespace taiko_note_look;

std::optional<EditorMessage> TaikoEditorMode::ScrollScore(IEditorContext &state, int direction)
{
    // Both Compose views (Realtime, Score) step one grid division, the same step the Audio view uses.
    RhythmTime stepped;
    if (auto refused = Assign(stepped, StepEditorTimeline(state.Document().Timeline(), state.TimeMilliseconds(),
                                                          state.Score().division, direction)))
        return refused;
    return state.Seek(stepped.count() / 1000.0);
}

void TaikoEditorMode::DrawChart(IEditorModeDrawing &canvas, const IEditorContext &state,
                                const TextCatalog &catalog)
{
    areas_ = canvas.Areas();
    noteHits_.clear();
    bodyHits_.clear();
    rangeEdgeHits_.clear();
    for (auto *view : views_)
        view->ClearGrid();
    // A long note waiting for its end: from its first press to the pointer, and the notes it would replace faded.
    replacing_.clear();
    const auto end = hover_ ? hover_ : pending_;
    if (pending_)
        replacing_ = OverlappedNotes(state.Document(), std::min(*pending_, *end), std::max(*pending_, *end));
    View(state).Draw(*this, canvas, state, catalog);
    if (pending_)
        View(state).DrawPlacement(*this, canvas, state, std::min(*pending_, *end), std::max(*pending_, *end), tool_);
}

std::optional<Point> TaikoEditorMode::PickPoint(const IEditorContext &state, const Point point) const
{
    const auto &view = View(state);
    const auto area = view.EditArea(areas_);
    if (!area || !area->Contains(point))
        return std::nullopt;
    return view.PickPoint(areas_, point);
}

const TaikoEditorMode::NoteHit *TaikoEditorMode::NoteHitAt(const IEditorContext &state, Point point) const
{
    const auto nearest = std::ranges::min_element(noteHits_, {}, [point](const NoteHit &n)
                                                  { return std::hypot(n.point.x - point.x, n.point.y - point.y); });
    const float hitRadius = View(state).HitRadius();
    if (nearest == noteHits_.end() || std::hypot(nearest->point.x - point.x, nearest->point.y - point.y) >= hitRadius)
        return nullptr;
    return &*nearest;
}

std::optional<std::size_t> TaikoEditorMode::NoteAt(const IEditorContext &state, const Point point) const
{
    const auto picked = PickPoint(state, point);
    if (!picked)
        return std::nullopt;
    if (const auto *hit = NoteHitAt(state, *picked))
        return hit->order;
    const auto body =
        std::ranges::find_if(bodyHits_, [&picked](const auto &hit) { return hit.bounds.Contains(*picked); });
    if (body != bodyHits_.end())
        return body->order;
    return std::nullopt;
}

std::optional<EditorMessage> TaikoEditorMode::EditScore(IEditorContext &state, Point point, bool erase)
{
    const auto picked = PickPoint(state, point);
    if (!picked)
        return std::nullopt;
    // Where a press on the score moves the cursor, the score stays where it is.
    HoldScorePlace(state);
    const auto *nearest = NoteHitAt(state, *picked);
    const bool hitsNote = nearest != nullptr;
    if (erase || !PlacesNotes())
    {
        if (hitsNote)
        {
            if (erase)
                state.DeleteNote(nearest->order);
            else
            {
                const std::array ids{nearest->order};
                state.SelectNotes(ids);
            }
            state.RequestRebuild();
            return std::nullopt;
        }
        if (erase)
            return std::nullopt;
        const auto body =
            std::ranges::find_if(bodyHits_, [&picked](const auto &hit) { return hit.bounds.Contains(*picked); });
        if (body != bodyHits_.end())
        {
            const std::array ids{body->order};
            state.SelectNotes(ids);
            state.RequestRebuild();
            return std::nullopt;
        }
        state.SelectNotes({});
        // Inspect only picks: a click beside the notes leaves the cursor where it is.
        if (tool_ == InspectToolId)
        {
            state.RequestRebuild();
            return std::nullopt;
        }
    }
    if (const auto p = View(state).PlacePosition(point))
        return PlaceNote(state, *p);
    return std::nullopt;
}

int TaikoEditorMode::VisualTool(const PatternNote &note)
{

    if (note.keyType == static_cast<int>(TaikoNoteType::Buzz))
    {
        std::vector<Diagnostic> diagnostics;
        if (ReadBuzzAction(note, diagnostics) == TaikoAction::Kat)
            return KatBuzzTool;
    }
    return note.keyType;
}

std::wstring TaikoEditorMode::LongNoteCaption(const IEditorDocument &document, const PatternNote &head,
                                              const PatternNote &tail,
                                              const TaikoEditorTextSet &text) const
{

    const int id = VisualTool(head);
    const std::wstring name(Name(id, text.toolVariants));
    std::vector<Diagnostic> diagnostics;
    if (UsesTickDivision(id))
    {
        const auto division = ReadPositiveOption(head, TickDivision, 16, diagnostics);
        // Persisted TickDivision divides a whole note; a quarter-note beat is 1/4.
        return name + L" | " + std::wstring(text.tickInterval) + L" " +
               (division ? utf8::ToWideLossy(Fraction(Rational{4, static_cast<std::int64_t>(*division)})) + L" " +
                               std::wstring(text.beats)
                         : L"?");
    }
    // A long note play drops for its ticks (GAME-06) has no automatic count.
    const auto automatic = AutoHitCount(document.Timeline(), head.position, tail.position);
    const auto count = automatic ? ReadHitCount(head, *automatic, diagnostics) : std::nullopt;
    return name + L" | " + (count ? std::to_wstring(*count) : L"?") + L" " + std::wstring(text.hits);
}

const std::filesystem::path &TaikoEditorMode::SkinImage(const SkinSetSelection &skin, std::wstring_view file)
{
    // Path resolution can probe external skin files. Do it once per selected
    // skin revision; the common renderer continues to own/caches image handles.
    const auto revision = skin.Revision();
    if (skinRevision_ != revision)
    {
        skinImagePaths_.clear();
        skinRevision_ = revision;
    }
    const auto cached = skinImagePaths_.find(file);
    if (cached != skinImagePaths_.end())
        return cached->second;
    return skinImagePaths_.emplace(std::wstring(file), InGame(skin, file)).first->second;
}

void TaikoEditorMode::Circle(IEditorModeDrawing &canvas, float x, float y, int type, float radius, const float alpha)
{
    const auto look = LookOf(type);
    const bool custom = look.focus;
    const bool big = look.big;
    const auto color = ColorOf(type);
    const auto file = type == static_cast<int>(TaikoNoteType::Balloon)    ? L"Balloon"
                      : type == static_cast<int>(TaikoNoteType::DengDeng) ? L"DengDeng"
                      : big                                               ? L"bignote"
                                                                          : L"note";
    // Balloon/DengDeng art is the plate as its top square with the knot or handle below (128 x 160).
    const float height = custom ? radius * 2.5F : radius * 2;
    const Rect bounds{x - radius, y - radius, radius * 2, height};
    const auto faded = [alpha](Color tint) {
        tint.alpha *= alpha;
        return tint;
    };
    canvas.Image(bounds, SkinImage(canvas.Skin(), file), faded(custom ? White : color));
    if (!custom)
        canvas.Image(bounds, SkinImage(canvas.Skin(), big ? L"bigcircleoverlay" : L"noteoverlay"), faded(White));
}

namespace
{
    // The skin draws long notes for a vertical lane; the editor's lanes run across, so each part turns a quarter
    // clockwise: the body's width lies across the lane and the tail's round end points away from the head.
    constexpr std::uint8_t AcrossLane = 1;

    // Buzz ticks are diamonds, the others dots.
    std::wstring_view TickPicture(const int type) noexcept
    {
        return LookOf(type).buzz ? L"BuzzTickDiamond" : L"TickMarker";
    }
} // namespace

float TaikoEditorMode::LongNoteParts(IEditorModeDrawing &canvas, const float from, const float to, const float y,
                                     const int type, const float diameter, const bool tail, const float alpha)
{
    // As play joins them (GameplayNoteView): the body from the head's centre stretched to the end, its overlay over it,
    // and the tail whose near edge is half a head before the end. Each part's size is the skin picture's at the scale
    // that makes the head picture `diameter` wide; a canvas that reads no sizes keeps the Default Skin's proportions.
    const bool big = LookOf(type).big;
    const auto &skin = canvas.Skin();
    const auto headSize = canvas.SkinImageSize(SkinImage(skin, big ? L"bignote" : L"note"));
    const float scale = headSize && headSize->width > 0 ? diameter / headSize->width : 0;
    const auto sized = [&](const std::filesystem::path &part) {
        const auto size = scale > 0 ? canvas.SkinImageSize(part) : std::nullopt;
        return size ? PhantomCore::Size{size->width * scale, size->height * scale} : PhantomCore::Size{diameter, diameter};
    };
    auto color = ColorOf(type);
    color.alpha *= alpha;
    const Color overlay{1, 1, 1, alpha};
    const auto &body = SkinImage(skin, big ? L"BigLNBody" : L"LNBody");
    const float across = sized(body).width;
    if (to > from)
    {
        const Rect bounds{from, y - across * .5F, to - from, across};
        canvas.TurnedImage(bounds, body, color, AcrossLane);
        canvas.TurnedImage(bounds, SkinImage(skin, big ? L"BigLNBodyOverlay" : L"LNBodyOverlay"), overlay, AcrossLane);
    }
    if (!tail)
        return across;
    const auto &end = SkinImage(skin, big ? L"BigLNTail" : L"LNTail");
    const auto size = sized(end);
    // Turned, the picture's height lies along the lane and its width across it.
    const Rect bounds{to - diameter * .5F, y - size.width * .5F, size.height, size.width};
    canvas.TurnedImage(bounds, end, color, AcrossLane);
    canvas.TurnedImage(bounds, SkinImage(skin, big ? L"BigLNTailOverlay" : L"LNTailOverlay"), overlay, AcrossLane);
    return across;
}

PhantomCore::Size TaikoEditorMode::LongNoteTickSize(IEditorModeDrawing &canvas, const int type, const float diameter)
{
    // The picture's size against the head as in play; without sizes the Default Skin's tick, half a note. Across the
    // lane lies the picture's width (it turns a quarter).
    const auto &skin = canvas.Skin();
    const auto headSize = canvas.SkinImageSize(SkinImage(skin, LookOf(type).big ? L"bignote" : L"note"));
    const auto tickSize = canvas.SkinImageSize(SkinImage(skin, TickPicture(type)));
    const bool known = headSize && tickSize && headSize->width > 0;
    if (!known)
        return {diameter * .5F, diameter * .5F};
    const float scale = diameter / headSize->width;
    return {tickSize->height * scale, tickSize->width * scale};
}

void TaikoEditorMode::LongNoteTick(IEditorModeDrawing &canvas, const float x, const float y, const int type,
                                   const PhantomCore::Size size, const float alpha)
{
    canvas.TurnedImage({x - size.width * .5F, y - size.height * .5F, size.width, size.height},
                       SkinImage(canvas.Skin(), TickPicture(type)), {1, 1, 1, alpha}, AcrossLane);
}

std::optional<Rational> TaikoEditorMode::TickStep(const PatternNote &head)
{
    if (!UsesTickDivision(head.keyType))
        return std::nullopt;
    std::vector<Diagnostic> diagnostics;
    const auto division = ReadPositiveOption(head, TickDivision, 16, diagnostics);
    if (!division)
        return std::nullopt;
    return Rational{1, static_cast<std::int64_t>(*division)};
}

void TaikoEditorMode::LongNoteIcon(IEditorModeDrawing &canvas, Rect place, int type, float radius)
{
    // Rolls, balloons and buzzes read as long notes: a body as thick as the lane's, with a round end.
    const float y = place.y + place.height * .5F, headX = place.x + radius, endX = place.x + place.width;
    const float thickness = radius * 1.5F;
    canvas.Box({headX, y - thickness * .5F, endX - headX, thickness}, ColorOf(type), thickness * .5F);
    Circle(canvas, headX, y, type, radius);
}

namespace
{
    // The tools drawn by a skin picture instead of a note: the picture stands on the button's centre.
    struct ToolPicture
    {
        TaikoNoteType note;
        std::wstring_view file;
    };
    constexpr std::array ToolPictures{ToolPicture{TaikoNoteType::Balloon, L"Editor/ToolBalloon.png"},
                                      ToolPicture{TaikoNoteType::DengDeng, L"Editor/ToolDengDeng.png"}};
    // The pictures are square and draw the note's radius 1/PictureRadiusShare of their side.
    constexpr float PictureRadiusShare = 2.8F;
    // A Tick Roll's head carries a white dot of this share of its radius.
    constexpr float TickDotShare = .3F;
} // namespace

void TaikoEditorMode::ToolArt(IEditorModeDrawing &canvas, const Rect place, const int tool, const float radius)
{
    constexpr float BigScale = 1.4F, LongInset = 4;
    const float size = IsBig(tool) ? radius * BigScale : radius;
    const Tool *const known = Find(tool);
    const auto picture = known == nullptr ? ToolPictures.end()
                                          : std::ranges::find(ToolPictures, known->note, &ToolPicture::note);
    if (picture != ToolPictures.end())
    {
        const float side = radius * PictureRadiusShare;
        canvas.Image({place.x + (place.width - side) * .5F, place.y + (place.height - side) * .5F, side, side},
                     canvas.Skin().Resolve(std::filesystem::path{picture->file}), White);
        return;
    }
    if (known == nullptr || !FindTaikoNote(static_cast<int>(known->note))->longNote)
    {
        Circle(canvas, place.x + place.width * .5F, place.y + place.height * .5F, tool, size);
        return;
    }
    const Rect inset{place.x + LongInset, place.y, place.width - LongInset * 2, place.height};
    LongNoteIcon(canvas, inset, tool, size);
    if (UsesTickDivision(tool) && !LookOf(tool).buzz)
    {
        const float dot = size * TickDotShare;
        canvas.Box({inset.x + size - dot, place.y + (place.height - dot * 2) * .5F, dot * 2, dot * 2}, White, dot);
    }
}

void TaikoEditorMode::DrawNotePanel(IEditorModeDrawing &drawing)
{
    constexpr float KindRadius = 7;
    for (const auto &[place, tool] : notePanel_.Kinds())
        ToolArt(drawing, place, tool, KindRadius);
}

void TaikoEditorMode::DrawPatternNote(IEditorModeDrawing &canvas, Point center, float radius, int key)
{
    Circle(canvas, center.x, center.y, key, IsBig(key) ? radius : radius * .78F);
}
