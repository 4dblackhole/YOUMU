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
#include <algorithm>
#include <limits>
#include <locale>
#include <sstream>
#include <tuple>
using namespace PhantomCore;

using namespace editor_ui;
using namespace taiko_editor_layout;
using namespace taiko_note_look;

std::optional<EditError> TaikoEditorMode::ScrollScore(IEditorContext &state, int direction)
{
    // Both Compose views (Realtime, Score) step one grid division, the same step the Audio view uses.
    return state.Seek(StepEditorTimeline(state.Document().Timeline(), state.TimeMilliseconds(),
                                         state.Score().division, direction).count() / 1000.0);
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

std::optional<EditError> TaikoEditorMode::EditScore(IEditorContext &state, Point point, bool erase)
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
               (division ? Wide(Fraction(Rational{4, static_cast<std::int64_t>(*division)})) + L" " +
                               std::wstring(text.beats)
                         : L"?");
    }
    const auto count = ReadHitCount(
        head, AutoHitCount(document.Timeline(), head.position, tail.position), diagnostics);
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

void TaikoEditorMode::LongNoteIcon(IEditorModeDrawing &canvas, Rect place, int type, float radius)
{
    // Rolls, balloons and buzzes read as long notes: a body as thick as the lane's, with a round end.
    const float y = place.y + place.height * .5F, headX = place.x + radius, endX = place.x + place.width;
    const float thickness = radius * 1.5F;
    canvas.Box({headX, y - thickness * .5F, endX - headX, thickness}, ColorOf(type), thickness * .5F);
    Circle(canvas, headX, y, type, radius);
}

void TaikoEditorMode::ToolArt(IEditorModeDrawing &canvas, const Rect place, const int tool, const float radius)
{
    constexpr float BigScale = 1.4F, LongInset = 4;
    const float size = IsBig(tool) ? radius * BigScale : radius;
    const Tool *const known = Find(tool);
    if (known != nullptr && FindTaikoNote(static_cast<int>(known->note))->longNote)
        LongNoteIcon(canvas, {place.x + LongInset, place.y, place.width - LongInset * 2, place.height}, tool, size);
    else
        Circle(canvas, place.x + place.width * .5F, place.y + place.height * .5F, tool, size);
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
