#include "../../EditorNodes.h"
#include "../../EditorSupport.h"
#include "TaikoEditorMode.h"
#include "Parsing/ChartParser.h"
#include "Presentation/BackgroundLayout.h"
#include "Presentation/DisplayText.h"
#include "Presentation/UiCanvas.h"
#include "Utf8/Utf8.h"
#include <algorithm>
#include <format>
#include <tuple>
#include <type_traits>
#include <utility>
#include <sstream>
using namespace editor_ui;

namespace
{
    std::string JoinTags(const std::vector<std::string> &tags)
    {
        std::string result;
        for (const auto &tag : tags)
            result += (result.empty() ? "" : ", ") + tag;
        return result;
    }
    // The text without the spaces and tabs around it.
    [[nodiscard]] std::string Trimmed(const std::string &text)
    {
        const auto first = text.find_first_not_of(" \t");
        return first == std::string::npos ? std::string{} : text.substr(first, text.find_last_not_of(" \t") - first + 1);
    }
    std::vector<std::string> SplitTags(const std::string &value)
    {
        std::vector<std::string> result;
        std::istringstream in(value);
        std::string tag;
        while (std::getline(in, tag, ','))
        {
            if (auto trimmed = Trimmed(tag); !trimmed.empty())
                result.push_back(std::move(trimmed));
        }
        return result;
    }
    // Writes the typed text into the draft pattern, or returns why the text is rejected.
    using Apply = std::function<std::optional<EditorMessage>(PatternDocument &, const std::string &)>;
    // A field that takes its text as typed.
    template <class Set> Apply TextValue(Set set)
    {
        return [set](PatternDocument &d, const std::string &value) -> std::optional<EditorMessage>
        {
            set(d, value);
            return std::nullopt;
        };
    }
    // A number field: a typo is rejected with the words Number throws for it.
    template <class Set> Apply NumberValue(Set set)
    {
        return [set](PatternDocument &d, const std::string &value) -> std::optional<EditorMessage>
        {
            const auto number = ParseNumber(value);
            if (const auto *rejected = std::get_if<EditorMessage>(&number))
                return *rejected;
            // A setter may refuse the number itself (LevelValue); a plain one only writes it.
            if constexpr (std::is_void_v<decltype(set(d, std::get<double>(number)))>)
            {
                set(d, std::get<double>(number));
                return std::nullopt;
            }
            else
                return set(d, std::get<double>(number));
        };
    }
    // A level field (judgement, HP): a typo or a value off the level grid is rejected with the level's own words.
    template <class Level, class Set> Apply LevelValue(Set set)
    {
        return NumberValue([set](PatternDocument &d, double value) -> std::optional<EditorMessage> {
            const auto level = Level::From(value);
            if (!level)
                return EditorMessage::Literal(std::string(Level::Requirement));
            set(d, *level);
            return std::nullopt;
        });
    }
    // Four columns: the song's YMM (EDIT-01.25), the pattern's own values, its files, and the hit-sound table.
    constexpr std::size_t SongColumn = 0, PatternColumn = 1, FilesColumn = 2, SoundsColumn = 3, ColumnCount = 4;
    // Each column's share of the width the gaps leave.
    constexpr std::array<float, ColumnCount> ColumnShares{1.F, 1.F, 1.05F, .8F};
    struct Columns
    {
        std::array<float, ColumnCount> lefts{};
        std::array<float, ColumnCount> widths{};
        float top{};
        float bottom{}; // The body's.
    };
    constexpr float ColumnGap = 48, ColumnInset = 24, TopInset = 14, HeadingRoom = 36, RowStep = 62;
    constexpr float FieldDrop = 20, FieldHeight = 32, FieldGap = 10;
    constexpr float EditListWidth = 88, EditListGap = 8;
    // The BG as the play screen shows it, in a 16:9 box as wide as its column (narrower on a very wide screen, where
    // the rows under it would leave the body); then its path's row, and its X, Y and Center.
    constexpr float ScreenWidth = ui_canvas::ReferenceSize.width, ScreenHeight = ui_canvas::ReferenceSize.height;
    constexpr float BackgroundGap = 8, OffsetFieldWidth = 72, CenterWidth = 88;
    constexpr float BackgroundRows = BackgroundGap + RowStep + FieldDrop + FieldHeight;
    constexpr float SoundStep = 42, TableWidth = 140, TableHeight = 32, TableGap = 12;
    // What only reads: headings, the file captions over their values, the hit sound rows' id and path, the BG box's
    // "NO IMAGE" in its middle.
    constexpr float HeadingSize = 16, HeadingHeight = 22, CaptionSize = 12, CaptionHeight = 18;
    constexpr float ValueDrop = 26, ValueSize = 14, ValueHeight = 22;
    constexpr float SoundTextDrop = 10, SoundIdWidth = 28, SoundPathLeft = 32, SoundIdSize = 15, SoundPathSize = 13;
    constexpr float SoundTextHeight = 20, NoImageSize = 11, NoImageWidth = 80, NoImageHeight = 16, NoImageIndent = 10;
    // The Chart by window's columns.
    constexpr std::size_t NameColumn = 0, RomanizedColumn = 1;

    [[nodiscard]] Columns ColumnsOf(const PhantomCore::Rect body) noexcept
    {
        const float inner = body.width - ColumnInset * 2 - ColumnGap * static_cast<float>(ColumnCount - 1);
        float shares = 0;
        for (const float share : ColumnShares)
            shares += share;
        Columns columns;
        float left = body.x + ColumnInset;
        for (std::size_t column = 0; column < ColumnCount; ++column)
        {
            columns.widths[column] = inner * ColumnShares[column] / shares;
            columns.lefts[column] = left;
            left += columns.widths[column] + ColumnGap;
        }
        columns.top = body.y + TopInset;
        columns.bottom = body.y + body.height;
        return columns;
    }

    // The BG box of the files column, under the music and effect file rows.
    [[nodiscard]] PhantomCore::Rect BackgroundBox(const Columns &columns) noexcept
    {
        const float top = columns.top + HeadingRoom + RowStep * 2 + FieldDrop;
        const float room = columns.bottom - TopInset - BackgroundRows - top;
        const float width = std::min(columns.widths[FilesColumn], room * ScreenWidth / ScreenHeight);
        return {columns.lefts[FilesColumn], top, width, width * ScreenHeight / ScreenWidth};
    }

    // A pattern value's field under its caption in a row RowStep high.
    [[nodiscard]] PhantomCore::Rect FieldIn(const float x, const float y, const float width) noexcept
    {
        return {x, y + FieldDrop, width, FieldHeight};
    }

    // Whether the values the Metadata form edits are the same in both patterns.
    [[nodiscard]] bool SameMetadata(const PatternDocument &left, const PatternDocument &right)
    {
        const bool names = std::tie(left.name, left.romanizedName, left.makers, left.tags) ==
                           std::tie(right.name, right.romanizedName, right.makers, right.tags);
        const bool levels = left.judgementLevel.Format() == right.judgementLevel.Format() &&
                            left.hpLevel.Format() == right.hpLevel.Format();
        const bool numbers = std::tie(left.baseBpm, left.patternOffsetMilliseconds, left.backgroundOffsetX,
                                      left.backgroundOffsetY, left.backgroundFile) ==
                             std::tie(right.baseBpm, right.patternOffsetMilliseconds, right.backgroundOffsetX,
                                      right.backgroundOffsetY, right.backgroundFile);
        return names && levels && numbers;
    }

    // Puts the edited pattern into the document, which validates the whole pattern, or returns why it is refused.
    // Values left as they are record nothing (no edit, no unsaved mark).
    [[nodiscard]] std::optional<EditorMessage> ReplacePattern(IEditorContext &state, PatternDocument pattern)
    {
        if (SameMetadata(pattern, state.Document().Pattern()))
            return std::nullopt;
        if (auto refused = state.Replace(std::move(pattern), state.Document().Effects()))
            return refused;
        state.RequestRebuild();
        return std::nullopt;
    }

    // Puts an edit of the display header (name, makers, tags, the BG) into the document, which keeps its notes, timing
    // and effects and checks the BG, or returns why it is refused. Values left as they are record nothing.
    [[nodiscard]] std::optional<EditorMessage> ReplacePatternHeader(IEditorContext &state, PatternDocument pattern)
    {
        if (SameMetadata(pattern, state.Document().Pattern()))
            return std::nullopt;
        if (auto refused = state.ReplaceHeader(std::move(pattern)))
            return refused;
        state.RequestRebuild();
        return std::nullopt;
    }

    // How a field's edit goes into the document: ReplacePatternHeader for a display value, ReplacePattern for one the
    // notes, timing or judgement depend on.
    using PatternWrite = std::optional<EditorMessage> (*)(IEditorContext &, PatternDocument);

    // Puts a new BG offset into the document as one edit, or returns why it is refused.
    [[nodiscard]] std::optional<EditorMessage> ReplaceBackgroundOffset(IEditorContext &state, const PositionValue offset)
    {
        auto pattern = state.Document().Pattern();
        pattern.backgroundOffsetX = offset.x;
        pattern.backgroundOffsetY = offset.y;
        return ReplacePatternHeader(state, std::move(pattern));
    }

    // Commits typed text into the pattern.
    [[nodiscard]] IEditorModeForm::Commit PatternCommit(IEditorContext &state, Apply apply, PatternWrite write)
    {
        return [&state, apply = std::move(apply), write](const std::string &typed) -> std::optional<EditorMessage>
        {
            auto p = state.Document().Pattern();
            if (auto rejected = apply(p, typed))
                return rejected;
            if (auto refused = write(state, std::move(p)))
                return refused;
            return std::nullopt;
        };
    }

    // Chart by on one line, the representative first.
    [[nodiscard]] std::wstring MakerSummary(const PatternDocument &pattern)
    {
        std::wstring names;
        for (const auto &maker : pattern.makers)
        {
            if (!maker.name.empty())
                names += (names.empty() ? L"" : L", ") + utf8::ToWideLossy(maker.name);
        }
        return names.empty() ? std::wstring(display_text::NoValue) : names;
    }

    // The list window's rows: a maker each.
    [[nodiscard]] EditableList MakerList(const PatternDocument &pattern, const TextCatalog &catalog)
    {
        EditableList list{std::wstring(Editor(catalog).makers),
                          {std::wstring(catalog.Get("Editor.listName")), std::wstring(catalog.Get("Editor.listRomanized"))},
                          {},
                          true};
        for (const auto &maker : pattern.makers)
            list.rows.push_back({utf8::ToWideLossy(maker.name), utf8::ToWideLossy(maker.romanized)});
        return list;
    }

    // Writes the window's rows into the pattern. A row without a name is no maker. Only when no row has one, a romanized
    // name without its maker stays, as a file may hold it.
    void SetMakers(PatternDocument &pattern, const std::vector<EditableListRow> &rows)
    {
        std::vector<PatternMaker> named, unnamed;
        for (const auto &row : rows)
        {
            PatternMaker maker{Trimmed(utf8::ToUtf8Lossy(row[NameColumn])), Trimmed(utf8::ToUtf8Lossy(row[RomanizedColumn]))};
            if (!maker.name.empty())
                named.push_back(std::move(maker));
            else if (!maker.romanized.empty() && unnamed.empty())
                unnamed.push_back(std::move(maker));
        }
        pattern.makers = std::move(named.empty() ? unnamed : named);
    }

    // The hit sound table as the text the Windows editor shows, from the document as it is now.
    [[nodiscard]] std::string SoundTable(const IEditorContext &state)
    {
        std::string sounds;
        for (const auto &[id, path] : state.Document().Effects().hitSounds)
            sounds += id + ": " + utf8::PathToUtf8Lossy(path) + "\n";
        return sounds;
    }

    // The song's names or artists on one line, the representative first.
    [[nodiscard]] std::wstring NameSummary(const std::vector<std::string> &names)
    {
        std::wstring joined;
        for (const auto &name : names)
        {
            if (!name.empty())
                joined += (joined.empty() ? L"" : L", ") + utf8::ToWideLossy(name);
        }
        return joined.empty() ? std::wstring(display_text::NoValue) : joined;
    }

    // Puts the edited YMM into the document, which checks it, or returns why it is refused. Values left as they are
    // record nothing. A form without a YMM declares no song field, so there is always one here.
    [[nodiscard]] std::optional<EditorMessage> ReplaceSong(IEditorContext &state, MusicDocument music)
    {
        const auto &current = state.Document().Music();
        if (!current || music == *current)
            return std::nullopt;
        if (auto refused = state.ReplaceMusic(std::move(music)))
            return refused;
        state.RequestRebuild();
        return std::nullopt;
    }

    // Commits typed text into the song's YMM.
    [[nodiscard]] IEditorModeForm::Commit SongCommit(IEditorContext &state,
                                                     std::function<void(MusicDocument &, const std::string &)> set)
    {
        return [&state, set = std::move(set)](const std::string &typed) -> std::optional<EditorMessage> {
            const auto &current = state.Document().Music();
            if (!current)
                return std::nullopt;
            auto music = *current;
            set(music, typed);
            return ReplaceSong(state, std::move(music));
        };
    }

    // The Title list window: a name each, the representative first.
    [[nodiscard]] EditableList TitleList(const MusicDocument &music, const TextCatalog &catalog)
    {
        EditableList list{std::wstring(catalog.Get("Editor.songTitle")), {std::wstring(catalog.Get("Editor.listName"))},
                          {}, true};
        for (const auto &name : music.names)
            list.rows.push_back({utf8::ToWideLossy(name)});
        return list;
    }

    // The Artist list window: a role and a name each (the role is the word in the YMM key, `Artist Vocal:`).
    [[nodiscard]] EditableList ArtistList(const MusicDocument &music, const TextCatalog &catalog)
    {
        EditableList list{std::wstring(catalog.Get("Editor.songArtist")),
                          {std::wstring(catalog.Get("Editor.listRole")), std::wstring(catalog.Get("Editor.listName"))},
                          {},
                          true};
        for (std::size_t index = 0; index < music.artists.size(); ++index)
        {
            const auto role = index < music.artistRoles.size() ? music.artistRoles[index] : std::string{};
            list.rows.push_back({utf8::ToWideLossy(role), utf8::ToWideLossy(music.artists[index])});
        }
        return list;
    }

    // Writes the Title window's rows into the YMM: a row without a name is no title.
    void SetTitles(MusicDocument &music, const std::vector<EditableListRow> &rows)
    {
        music.names.clear();
        for (const auto &row : rows)
        {
            if (auto name = Trimmed(utf8::ToUtf8Lossy(row[NameColumn])); !name.empty())
                music.names.push_back(std::move(name));
        }
    }

    // Writes the Artist window's rows into the YMM: a row without a name is no artist.
    constexpr std::size_t RoleColumn = 0, ArtistNameColumn = 1;
    void SetArtists(MusicDocument &music, const std::vector<EditableListRow> &rows)
    {
        music.artists.clear();
        music.artistRoles.clear();
        for (const auto &row : rows)
        {
            auto name = Trimmed(utf8::ToUtf8Lossy(row[ArtistNameColumn]));
            if (name.empty())
                continue;
            music.artists.push_back(std::move(name));
            music.artistRoles.push_back(Trimmed(utf8::ToUtf8Lossy(row[RoleColumn])));
        }
    }
} // namespace

void TaikoEditorMode::DrawMetadata(IEditorModeDrawing &canvas, const IEditorContext &state, const TextCatalog &catalog)
{
    const auto body = canvas.Areas().body;
    const Columns columns = ColumnsOf(body);
    const auto &lefts = columns.lefts;
    const auto &widths = columns.widths;
    for (std::size_t column = 1; column < lefts.size(); ++column)
        canvas.Box({lefts[column] - ColumnInset, body.y, 1, body.height}, ui_colors::theme::Rule);
    const std::array<std::string_view, ColumnCount> headings{"Editor.metadataSong", "Editor.metadataPattern",
                                                             "Editor.metadataFiles", "Editor.metadataHitSounds"};
    for (std::size_t column = 0; column < headings.size(); ++column)
        canvas.Text({lefts[column], columns.top, widths[column], HeadingHeight}, std::wstring(catalog.Get(headings[column])),
                    HeadingSize, ui_colors::theme::Ink);

    // Song: a chart opened without its YMM has no song values to edit.
    if (!state.Document().Music())
        canvas.Text({lefts[SongColumn], columns.top + HeadingRoom, widths[SongColumn], ValueHeight},
                    std::wstring(display_text::NoValue), ValueSize, ui_colors::theme::Caption);

    // Files: the song's YMM and the effect file are shown only (the song folder and the first save decide them).
    const auto &text = Editor(catalog);
    const auto &p = state.Document().Pattern();
    const float x1 = lefts[FilesColumn], w1 = widths[FilesColumn];
    float y = columns.top + HeadingRoom;
    const auto ymm = canvas.Areas().musicMetadata;
    canvas.Text({x1, y, w1, CaptionHeight}, std::wstring(text.ymmFile), CaptionSize, ui_colors::theme::Caption);
    canvas.Text({x1, y + ValueDrop, w1, ValueHeight},
                ymm ? ymm->filename().wstring() : std::wstring(display_text::NoValue), ValueSize,
                ui_colors::theme::InkSoft);
    y += RowStep;
    canvas.Text({x1, y, w1, CaptionHeight}, std::wstring(catalog.Get("Editor.effectFile")), CaptionSize,
                ui_colors::theme::Caption);
    canvas.Text({x1, y + ValueDrop, w1, ValueHeight},
                p.effectFile.empty() ? std::wstring(display_text::NoValue) : p.effectFile.wstring(),
                ValueSize, ui_colors::theme::InkSoft);
    // BG (under those two rows): the play screen's picture of it (cover, then the x/y offset) over its path and offset.
    const auto preview = canvas.Areas().background;
    const PhantomCore::Rect box = BackgroundBox(columns);
    // What a moved BG leaves uncovered is black, as on the play screen.
    canvas.Box(box, preview ? ChartBackgroundEdge : ui_colors::theme::ImageWell);
    if (!preview)
        canvas.Text({box.x + (box.width - NoImageWidth) * .5F + NoImageIndent,
                     box.y + (box.height - NoImageHeight) * .5F, NoImageWidth, NoImageHeight},
                    L"NO IMAGE", NoImageSize, ui_colors::theme::Caption);
    else
    {
        // The offset is in play screen units (720 high); the box shows that screen smaller.
        const float scale = box.height / ScreenHeight;
        const PositionValue offset = ShownBackgroundOffset(p);
        canvas.CoveredThumbnail(box, *preview,
                                {static_cast<float>(offset.x) * scale, static_cast<float>(offset.y) * scale},
                                {1, 1, 1, 1});
    }

    // Hit sounds: one row per sound; the button below them edits the table as text (ShowMetadata).
    const float x2 = lefts[SoundsColumn], w2 = widths[SoundsColumn];
    const float soundsTop = columns.top + HeadingRoom;
    std::size_t row = 0;
    for (const auto &[id, path] : state.Document().Effects().hitSounds)
    {
        const float rowY = soundsTop + SoundStep * static_cast<float>(row++);
        canvas.Text({x2, rowY + SoundTextDrop, SoundIdWidth, SoundTextHeight}, utf8::ToWideLossy(id), SoundIdSize, ui_colors::theme::Ink);
        canvas.Text({x2 + SoundPathLeft, rowY + SoundTextDrop, w2 - SoundPathLeft, SoundTextHeight}, path.wstring(),
                    SoundPathSize, ui_colors::theme::InkSoft);
        canvas.Box({x2, rowY + SoundStep - 1, w2, 1}, ui_colors::theme::Rule);
    }
    if (row == 0)
        canvas.Text({x2, soundsTop + SoundTextDrop, w2, SoundTextHeight}, std::wstring(display_text::NoValue),
                    SoundIdSize, ui_colors::theme::Caption);
}

PositionValue TaikoEditorMode::ShownBackgroundOffset(const PatternDocument &pattern) const noexcept
{
    return backgroundDrag_ ? backgroundDrag_->Value()
                           : PositionValue{pattern.backgroundOffsetX, pattern.backgroundOffsetY};
}

bool TaikoEditorMode::BeginMetadataDrag(const IEditorContext &state, const EditorModeAreas &areas,
                                        const PhantomCore::Point point)
{
    // The whole box takes the press, so a picture moved out of it can be brought back.
    if (!areas.background || !BackgroundBox(ColumnsOf(areas.body)).Contains(point))
        return false;
    const auto &pattern = state.Document().Pattern();
    backgroundDrag_.emplace(point, PositionValue{pattern.backgroundOffsetX, pattern.backgroundOffsetY});
    return true;
}

bool TaikoEditorMode::MoveMetadataDrag(const EditorModeAreas &areas, const PhantomCore::Point point)
{
    if (!backgroundDrag_)
        return false;
    // The frame's y points down, the offset's up.
    const float scale = BackgroundBox(ColumnsOf(areas.body)).height / ScreenHeight;
    const PositionValue shown = backgroundDrag_->Value();
    backgroundDrag_->Follow(point, {scale, -scale});
    return backgroundDrag_->Value() != shown;
}

std::optional<EditorMessage> TaikoEditorMode::EndMetadataDrag(IEditorContext &state)
{
    const auto ended = std::exchange(backgroundDrag_, std::nullopt);
    return ended ? ReplaceBackgroundOffset(state, ended->Value()) : std::nullopt;
}

void TaikoEditorMode::ShowMetadata(IEditorModeForm &form, IEditorContext &state, const TextCatalog &catalog)
{
    const auto &p = state.Document().Pattern();
    const auto &music = state.Document().Music();
    const MetadataShape shape{form.Areas().body, state.Document().Effects().hitSounds.size(), catalog.Revision(),
                              music.has_value()};
    // A form made again (a new editor screen) holds none of the ids declared on the last one.
    const bool held = metadata_.has_value() && form.Holds(metadata_->ids.name);
    if (!held || metadata_->shape != shape)
    {
        form.Reset();
        metadata_ = DeclareMetadata(form, state, catalog, shape);
    }
    const MetadataIds &ids = metadata_->ids;
    form.SetText(ids.romanizedName, utf8::ToWideLossy(p.romanizedName));
    form.SetText(ids.name, utf8::ToWideLossy(p.name));
    form.SetText(ids.makers, MakerSummary(p));
    form.SetText(ids.tags, utf8::ToWideLossy(JoinTags(p.tags)));
    form.SetText(ids.judgement, utf8::ToWideLossy(p.judgementLevel.Format()));
    form.SetText(ids.hp, utf8::ToWideLossy(p.hpLevel.Format()));
    using editor_nodes::NumberText;
    form.SetText(ids.baseBpm, NumberText(p.baseBpm));
    form.SetText(ids.offset, NumberText(p.patternOffsetMilliseconds));
    form.SetText(ids.background, p.backgroundFile.wstring());
    const PositionValue offset = ShownBackgroundOffset(p);
    form.SetText(ids.backgroundX, NumberText(offset.x));
    form.SetText(ids.backgroundY, NumberText(offset.y));
    if (!music)
        return;
    form.SetText(ids.song.titles, NameSummary(music->names));
    form.SetText(ids.song.romanizedTitle, utf8::ToWideLossy(music->romanizedName));
    form.SetText(ids.song.artists, NameSummary(music->artists));
    form.SetText(ids.song.romanizedArtist, utf8::ToWideLossy(music->romanizedArtist));
    form.SetText(ids.song.tags, utf8::ToWideLossy(JoinTags(music->tags)));
    form.SetText(ids.song.audio, music->audioFile.wstring());
}

TaikoEditorMode::MetadataForm TaikoEditorMode::DeclareMetadata(IEditorModeForm &form, IEditorContext &state,
                                                             const TextCatalog &catalog, const MetadataShape &shape)
{
    const auto &text = Editor(catalog);
    const Columns columns = ColumnsOf(shape.body);
    MetadataIds ids;
    // The pattern: the romanized name stands right below the name, as in the file. An empty one is fine: the romanized
    // display then shows the name as written.
    const float x0 = columns.lefts[PatternColumn], w0 = columns.widths[PatternColumn], half0 = (w0 - FieldGap) * .5F;
    float y = columns.top + HeadingRoom;
    // A field of the pattern: `write` is ReplacePatternHeader for a display value and ReplacePattern for the others.
    const auto field = [&](const PhantomCore::Rect rect, std::wstring caption, Apply apply, const bool number,
                           const PatternWrite write) {
        return form.Field(rect, std::move(caption), number, PatternCommit(state, std::move(apply), write));
    };
    ids.name = field(FieldIn(x0, y, w0), std::wstring(text.patternName),
                     TextValue([](auto &d, const auto &value) { d.name = value; }), false, ReplacePatternHeader);
    y += RowStep;
    ids.romanizedName = field(FieldIn(x0, y, w0), std::wstring(catalog.Get("Editor.romanizedName")),
                              TextValue([](auto &d, const auto &value) { d.romanizedName = value; }), false,
                              ReplacePatternHeader);
    y += RowStep;
    // Chart by: the makers on one line and the window that edits them, so any number of them keeps the rows below.
    ids.makers = form.Value(FieldIn(x0, y, w0 - EditListWidth - EditListGap), std::wstring(text.makers),
                            MakerSummary(state.Document().Pattern()));
    static_cast<void>(form.Button(FieldIn(x0 + w0 - EditListWidth, y, EditListWidth),
                                  std::wstring(catalog.Get("Editor.editList")), [&state, &catalog] {
                                      state.EditList({MakerList(state.Document().Pattern(), catalog),
                                                      [&state](const std::vector<EditableListRow> &rows) {
                                                          auto pattern = state.Document().Pattern();
                                                          SetMakers(pattern, rows);
                                                          return ReplacePatternHeader(state, std::move(pattern));
                                                      }});
                                  }));
    y += RowStep;
    ids.tags = field(FieldIn(x0, y, w0), std::wstring(text.tags),
                     TextValue([](auto &d, const auto &value) { d.tags = SplitTags(value); }), false,
                     ReplacePatternHeader);
    y += RowStep;
    ids.judgement = field(FieldIn(x0, y, half0), std::wstring(catalog.Get("Editor.accuracyDifficulty")),
                          LevelValue<JudgeLevel>([](auto &d, JudgeLevel level) { d.judgementLevel = level; }), true,
                          ReplacePattern);
    ids.hp = field(FieldIn(x0 + half0 + FieldGap, y, half0), std::wstring(catalog.Get("Editor.hp")),
                   LevelValue<HpLevel>([](auto &d, HpLevel level) { d.hpLevel = level; }), true, ReplacePattern);
    y += RowStep;
    ids.baseBpm = field(FieldIn(x0, y, half0), std::wstring(text.baseBpm),
                        NumberValue([](auto &d, double value) { d.baseBpm = value; }), true, ReplacePattern);
    ids.offset = field(FieldIn(x0 + half0 + FieldGap, y, half0), std::wstring(text.offsetMilliseconds),
                       NumberValue([](auto &d, double value) { d.patternOffsetMilliseconds = value; }), true,
                       ReplacePattern);

    // Files: under the BG box DrawMetadata draws, the BG's path, then its X/Y offset in 1280x720 logical units and
    // Center, which takes the offset back to 0 (the options' screen position row).
    const PhantomCore::Rect box = BackgroundBox(columns);
    const float x1 = columns.lefts[FilesColumn], w1 = columns.widths[FilesColumn];
    const float bgTop = box.y + box.height + BackgroundGap, offsetTop = bgTop + RowStep;
    ids.background = field(FieldIn(x1, bgTop, w1), std::wstring(catalog.Get("Editor.backgroundFile")),
                           TextValue([](auto &d, const auto &value) { d.backgroundFile = utf8::PathFromUtf8Lossy(value); }),
                           false, ReplacePatternHeader);
    ids.backgroundX = field(FieldIn(x1, offsetTop, OffsetFieldWidth), std::wstring(catalog.Get("Options.xLetter")),
                            NumberValue([](auto &d, double value) { d.backgroundOffsetX = value; }), true,
                            ReplacePatternHeader);
    ids.backgroundY = field(FieldIn(x1 + OffsetFieldWidth + FieldGap, offsetTop, OffsetFieldWidth),
                            std::wstring(catalog.Get("Options.yLetter")),
                            NumberValue([](auto &d, double value) { d.backgroundOffsetY = value; }), true,
                            ReplacePatternHeader);
    static_cast<void>(form.Button(FieldIn(x1 + w1 - CenterWidth, offsetTop, CenterWidth),
                                  std::wstring(catalog.Get("Options.screenPositionCenter")), [&state] {
                                      static_cast<void>(state.ReportRefusal(ReplaceBackgroundOffset(state, {})));
                                  }));

    // Hit sounds: the button under the rows edits the table in the Windows text editor (it has many lines).
    const float x2 = columns.lefts[SoundsColumn], w2 = columns.widths[SoundsColumn];
    // An empty table still takes a row: DrawMetadata writes its — there.
    const auto soundRows = static_cast<float>(std::max<std::size_t>(shape.hitSounds, 1));
    const float tableTop = columns.top + HeadingRoom + SoundStep * soundRows + TableGap;
    static_cast<void>(form.Button({x2, tableTop, std::min(w2, TableWidth), TableHeight}, std::wstring(text.hitSoundTable),
                                  [&state, &catalog] {
                                      const auto &labels = Editor(catalog);
                                      auto dialog = EditText(labels.hitSoundTable.data(), SoundTable(state), labels);
                                      if (auto *const failed = std::get_if<EditorMessage>(&dialog))
                                      {
                                          state.ReportRefusal(std::move(*failed));
                                          return;
                                      }
                                      const auto &edited = std::get<std::optional<std::string>>(dialog);
                                      if (!edited)
                                          return;
                                      const auto parsed = ChartParser{}.ParseEffect("[HitSounds]\n" + *edited);
                                      if (!parsed.Succeeded())
                                      {
                                          state.ReportRefusal(EditorMessage::Keyed("Editor.errors.hitSoundTable"));
                                          return;
                                      }
                                      auto effects = state.Document().Effects();
                                      effects.hitSounds = parsed.document.hitSounds;
                                      if (state.ReportRefusal(state.Replace(state.Document().Pattern(), std::move(effects))))
                                          return;
                                      state.RequestRebuild();
                                  }));
    if (shape.song)
        ids.song = DeclareSong(form, state, catalog,
                               {columns.lefts[SongColumn], columns.top + HeadingRoom, columns.widths[SongColumn], 0});
    return {shape, std::move(ids)};
}

TaikoEditorMode::SongIds TaikoEditorMode::DeclareSong(IEditorModeForm &form, IEditorContext &state,
                                                     const TextCatalog &catalog, const PhantomCore::Rect column)
{
    // The song's YMM in the file's order: names, their romanized line, artists, theirs, tags and the audio file.
    // Names and artists are lists, edited in the list window as Chart by is, so the rows below never move.
    const float x = column.x, width = column.width;
    const float summaryWidth = width - EditListWidth - EditListGap, buttonLeft = x + width - EditListWidth;
    float y = column.y;
    const auto field = [&](std::string_view caption, std::function<void(MusicDocument &, const std::string &)> set) {
        return form.Field(FieldIn(x, y, width), std::wstring(catalog.Get(caption)), false,
                          SongCommit(state, std::move(set)));
    };
    // A list field: its summary and the button that opens its list window (`list` makes the rows), whose rows go in
    // through `set`.
    const auto listField = [&](std::string_view caption, std::wstring summary, auto list, auto set) {
        const auto id = form.Value(FieldIn(x, y, summaryWidth), std::wstring(catalog.Get(caption)), std::move(summary));
        static_cast<void>(form.Button(
            FieldIn(buttonLeft, y, EditListWidth), std::wstring(catalog.Get("Editor.editList")),
            [&state, &catalog, list, set] {
                const auto &current = state.Document().Music();
                if (!current)
                    return;
                const auto apply = [&state, set](const std::vector<EditableListRow> &rows) {
                    const auto &now = state.Document().Music();
                    if (!now)
                        return std::optional<EditorMessage>{};
                    auto edited = *now;
                    set(edited, rows);
                    return ReplaceSong(state, std::move(edited));
                };
                state.EditList({list(*current, catalog), apply});
            }));
        return id;
    };
    const auto &music = *state.Document().Music();
    SongIds ids;
    ids.titles = listField("Editor.songTitle", NameSummary(music.names), TitleList, SetTitles);
    y += RowStep;
    ids.romanizedTitle = field("Editor.songRomanizedTitle",
                               [](auto &m, const auto &value) { m.romanizedName = Trimmed(value); });
    y += RowStep;
    ids.artists = listField("Editor.songArtist", NameSummary(music.artists), ArtistList, SetArtists);
    y += RowStep;
    ids.romanizedArtist = field("Editor.songRomanizedArtist",
                                [](auto &m, const auto &value) { m.romanizedArtist = Trimmed(value); });
    y += RowStep;
    ids.tags = field("Editor.tags", [](auto &m, const auto &value) { m.tags = SplitTags(value); });
    y += RowStep;
    // The audio file in the song's Music folder; the document refuses a path that leaves it.
    ids.audio = field("Editor.songAudio",
                      [](auto &m, const auto &value) { m.audioFile = utf8::PathFromUtf8Lossy(Trimmed(value)); });
    return ids;
}
