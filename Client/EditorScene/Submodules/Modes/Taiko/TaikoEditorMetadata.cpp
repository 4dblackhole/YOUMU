#include "../../EditorNodes.h"
#include "../../EditorSupport.h"
#include "TaikoEditorMode.h"
#include "Parsing/ChartParser.h"
#include "Presentation/DisplayText.h"
#include <algorithm>
#include <format>
#include <tuple>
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
    using Apply = std::function<std::optional<std::string>(PatternDocument &, const std::string &)>;
    // A field that takes its text as typed.
    template <class Set> Apply TextValue(Set set)
    {
        return [set](PatternDocument &d, const std::string &value) -> std::optional<std::string>
        {
            set(d, value);
            return std::nullopt;
        };
    }
    // A number field: a typo is rejected with the words Number throws for it.
    template <class Set> Apply NumberValue(Set set)
    {
        return [set](PatternDocument &d, const std::string &value) -> std::optional<std::string>
        {
            const auto number = ParseNumber(value);
            if (const auto *rejected = std::get_if<std::string>(&number))
                return *rejected;
            set(d, std::get<double>(number));
            return std::nullopt;
        };
    }
    // Three columns: the pattern's own values, its files, and the hit-sound table.
    struct Columns
    {
        std::array<float, 3> lefts{};
        std::array<float, 3> widths{};
        float top{};
    };
    constexpr float ColumnGap = 48, ColumnInset = 24, TopInset = 14, HeadingRoom = 36, RowStep = 62;
    constexpr float FieldDrop = 20, FieldHeight = 32, FieldGap = 10;
    constexpr float EditListWidth = 88, EditListGap = 8;
    constexpr float ThumbnailWidth = 128, ThumbnailHeight = 72, ThumbnailRoom = 140;
    constexpr float SoundStep = 42, TableWidth = 140, TableHeight = 32, TableGap = 12;
    // What only reads: headings, the file captions over their values, the hit sound rows' id and path, the thumbnail's
    // "NO IMAGE" in its middle.
    constexpr float HeadingSize = 16, HeadingHeight = 22, CaptionSize = 12, CaptionHeight = 18;
    constexpr float ValueDrop = 26, ValueSize = 14, ValueHeight = 22;
    constexpr float SoundTextDrop = 10, SoundIdWidth = 28, SoundPathLeft = 32, SoundIdSize = 15, SoundPathSize = 13;
    constexpr float SoundTextHeight = 20, NoImageSize = 11, NoImageWidth = 80, NoImageHeight = 16, NoImageIndent = 10;
    // The Chart by window's columns.
    constexpr std::size_t RomanizedColumn = 0, NameColumn = 1;

    [[nodiscard]] Columns ColumnsOf(const PhantomCore::Rect body) noexcept
    {
        const float inner = body.width - ColumnGap * 3;
        Columns columns;
        columns.widths = {inner / 3.05F, inner * 1.15F / 3.05F, inner * .9F / 3.05F};
        columns.lefts[0] = body.x + ColumnInset;
        columns.lefts[1] = columns.lefts[0] + columns.widths[0] + ColumnGap;
        columns.lefts[2] = columns.lefts[1] + columns.widths[1] + ColumnGap;
        columns.top = body.y + TopInset;
        return columns;
    }

    // A pattern value's field under its caption in a row RowStep high.
    [[nodiscard]] PhantomCore::Rect FieldIn(const float x, const float y, const float width) noexcept
    {
        return {x, y + FieldDrop, width, FieldHeight};
    }

    // Whether the values the Metadata form edits are the same in both patterns.
    [[nodiscard]] bool SameMetadata(const PatternDocument &left, const PatternDocument &right)
    {
        const bool names = std::tie(left.romanizedName, left.name, left.romanizedMaker, left.makers, left.tags) ==
                           std::tie(right.romanizedName, right.name, right.romanizedMaker, right.makers, right.tags);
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
    [[nodiscard]] std::optional<EditError> ReplacePattern(IEditorContext &state, PatternDocument pattern)
    {
        if (SameMetadata(pattern, state.Document().Pattern()))
            return std::nullopt;
        if (auto refused = state.Replace(std::move(pattern), state.Document().Effects()))
            return refused;
        state.RequestRebuild();
        return std::nullopt;
    }

    // Commits typed text into the pattern.
    [[nodiscard]] IEditorModeForm::Commit PatternCommit(IEditorContext &state, Apply apply)
    {
        return [&state, apply = std::move(apply)](const std::string &typed) -> std::optional<std::string> {
            auto p = state.Document().Pattern();
            if (auto rejected = apply(p, typed))
                return rejected;
            if (auto refused = ReplacePattern(state, std::move(p)))
                return std::move(refused->message);
            return std::nullopt;
        };
    }

    // Chart by on one line, the representative first.
    [[nodiscard]] std::wstring MakerSummary(const PatternDocument &pattern)
    {
        std::wstring names;
        for (const auto &maker : pattern.makers)
            names += (names.empty() ? L"" : L", ") + Wide(maker);
        return names.empty() ? std::wstring(display_text::NoValue) : names;
    }

    // The list window's rows: a maker each, the first with the file's one romanized line.
    [[nodiscard]] EditableList MakerList(const PatternDocument &pattern, const TextCatalog &catalog)
    {
        EditableList list{std::wstring(Editor(catalog).makers),
                          {{std::wstring(catalog.Get("Editor.listRomanized")), true},
                           {std::wstring(catalog.Get("Editor.listName")), false}},
                          {},
                          true};
        for (const auto &maker : pattern.makers)
            list.rows.push_back({std::wstring{}, Wide(maker)});
        if (list.rows.empty())
            list.rows.push_back({std::wstring{}, std::wstring{}});
        list.rows.front()[RomanizedColumn] = Wide(pattern.romanizedMaker);
        return list;
    }

    // Writes the window's rows into the pattern. A row without a name is no maker; the romanized line is the first
    // maker's, as the file says. Without any maker the first row's line stays.
    void SetMakers(PatternDocument &pattern, const std::vector<EditableListRow> &rows)
    {
        pattern.makers.clear();
        pattern.romanizedMaker = rows.empty() ? std::string{} : Trimmed(Utf8(rows.front()[RomanizedColumn]));
        for (const auto &row : rows)
        {
            auto name = Trimmed(Utf8(row[NameColumn]));
            if (name.empty())
                continue;
            if (pattern.makers.empty())
                pattern.romanizedMaker = Trimmed(Utf8(row[RomanizedColumn]));
            pattern.makers.push_back(std::move(name));
        }
    }

    // The hit sound table as the text the Windows editor shows, from the document as it is now.
    [[nodiscard]] std::string SoundTable(const IEditorContext &state)
    {
        std::string sounds;
        for (const auto &[id, path] : state.Document().Effects().hitSounds)
            sounds += id + ": " + Utf8(path.wstring()) + "\n";
        return sounds;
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
    const std::array<std::string_view, 3> headings{"Editor.metadataPattern", "Editor.metadataFiles",
                                                   "Editor.metadataHitSounds"};
    for (std::size_t column = 0; column < headings.size(); ++column)
        canvas.Text({lefts[column], columns.top, widths[column], HeadingHeight}, std::wstring(catalog.Get(headings[column])),
                    HeadingSize, ui_colors::theme::Ink);

    // Files: the song's YMM and the effect file are shown only (the song folder and the first save decide them).
    const auto &text = Editor(catalog);
    const auto &p = state.Document().Pattern();
    const float x1 = lefts[1], w1 = widths[1];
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
    y += RowStep;
    // BG: the whole image beside its path and x/y offset. It shows which image the chart uses, so the offset does not
    // move it; Preview and the play screen show where the offset puts it.
    const auto preview = canvas.Areas().background;
    const PhantomCore::Rect thumbnail{x1, y + FieldDrop, ThumbnailWidth, ThumbnailHeight};
    canvas.Box(thumbnail, ui_colors::theme::ImageWell);
    if (!preview)
        canvas.Text({thumbnail.x + (thumbnail.width - NoImageWidth) * .5F + NoImageIndent, thumbnail.y + (thumbnail.height - NoImageHeight) * .5F,
                     NoImageWidth, NoImageHeight},
                    L"NO IMAGE", NoImageSize, ui_colors::theme::Caption);
    else
        canvas.ContainedThumbnail(thumbnail, *preview, {1, 1, 1, 1});

    // Hit sounds: one row per sound; the button below them edits the table as text (ShowMetadata).
    const float x2 = lefts[2], w2 = widths[2];
    const float soundsTop = columns.top + HeadingRoom;
    std::size_t row = 0;
    for (const auto &[id, path] : state.Document().Effects().hitSounds)
    {
        const float rowY = soundsTop + SoundStep * static_cast<float>(row++);
        canvas.Text({x2, rowY + SoundTextDrop, SoundIdWidth, SoundTextHeight}, Wide(id), SoundIdSize, ui_colors::theme::Ink);
        canvas.Text({x2 + SoundPathLeft, rowY + SoundTextDrop, w2 - SoundPathLeft, SoundTextHeight}, path.wstring(),
                    SoundPathSize, ui_colors::theme::InkSoft);
        canvas.Box({x2, rowY + SoundStep - 1, w2, 1}, ui_colors::theme::Rule);
    }
    if (row == 0)
        canvas.Text({x2, soundsTop + SoundTextDrop, w2, SoundTextHeight}, std::wstring(display_text::NoValue),
                    SoundIdSize, ui_colors::theme::Caption);
}

void TaikoEditorMode::ShowMetadata(IEditorModeForm &form, IEditorContext &state, const TextCatalog &catalog)
{
    const auto &p = state.Document().Pattern();
    const MetadataShape shape{form.Areas().body, state.Document().Effects().hitSounds.size(), catalog.Revision()};
    // A form made again (a new editor screen) holds none of the ids declared on the last one.
    const bool held = metadata_.has_value() && form.Holds(metadata_->ids.name);
    if (!held || metadata_->shape != shape)
    {
        form.Reset();
        metadata_ = DeclareMetadata(form, state, catalog, shape);
    }
    const MetadataIds &ids = metadata_->ids;
    form.SetText(ids.romanizedName, Wide(p.romanizedName));
    form.SetText(ids.name, Wide(p.name));
    form.SetText(ids.makers, MakerSummary(p));
    form.SetText(ids.tags, Wide(JoinTags(p.tags)));
    form.SetText(ids.judgement, Wide(p.judgementLevel.Format()));
    form.SetText(ids.hp, Wide(p.hpLevel.Format()));
    using editor_nodes::NumberText;
    form.SetText(ids.baseBpm, NumberText(p.baseBpm));
    form.SetText(ids.offset, NumberText(p.patternOffsetMilliseconds));
    form.SetText(ids.background, p.backgroundFile.wstring());
    form.SetText(ids.backgroundX, NumberText(p.backgroundOffsetX));
    form.SetText(ids.backgroundY, NumberText(p.backgroundOffsetY));
}

TaikoEditorMode::MetadataForm TaikoEditorMode::DeclareMetadata(IEditorModeForm &form, IEditorContext &state,
                                                             const TextCatalog &catalog, const MetadataShape &shape)
{
    const auto &text = Editor(catalog);
    const Columns columns = ColumnsOf(shape.body);
    MetadataIds ids;
    // The pattern: each block starts with its romanized line, as in the file. An empty one is fine: the romanized
    // display then uses the text below it when that is already in Roman letters.
    const float x0 = columns.lefts[0], w0 = columns.widths[0], half0 = (w0 - FieldGap) * .5F;
    float y = columns.top + HeadingRoom;
    const auto field = [&](const PhantomCore::Rect rect, std::wstring caption, Apply apply, const bool number) {
        return form.Field(rect, std::move(caption), number, PatternCommit(state, std::move(apply)));
    };
    ids.romanizedName = field(FieldIn(x0, y, w0), std::wstring(catalog.Get("Editor.romanizedName")),
                              TextValue([](auto &d, const auto &value) { d.romanizedName = value; }), false);
    y += RowStep;
    ids.name = field(FieldIn(x0, y, w0), std::wstring(text.patternName),
                     TextValue([](auto &d, const auto &value) { d.name = value; }), false);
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
                                                          return ReplacePattern(state, std::move(pattern));
                                                      }});
                                  }));
    y += RowStep;
    ids.tags = field(FieldIn(x0, y, w0), std::wstring(text.tags),
                     TextValue([](auto &d, const auto &value) { d.tags = SplitTags(value); }), false);
    y += RowStep;
    ids.judgement = field(FieldIn(x0, y, half0), std::wstring(catalog.Get("Editor.accuracyDifficulty")),
                          NumberValue([](auto &d, double value) { d.judgementLevel = JudgeLevel{value}; }), true);
    ids.hp = field(FieldIn(x0 + half0 + FieldGap, y, half0), std::wstring(catalog.Get("Editor.hp")),
                   NumberValue([](auto &d, double value) { d.hpLevel = HpLevel{value}; }), true);
    y += RowStep;
    ids.baseBpm = field(FieldIn(x0, y, half0), std::wstring(text.baseBpm),
                        NumberValue([](auto &d, double value) { d.baseBpm = value; }), true);
    ids.offset = field(FieldIn(x0 + half0 + FieldGap, y, half0), std::wstring(text.offsetMilliseconds),
                       NumberValue([](auto &d, double value) { d.patternOffsetMilliseconds = value; }), true);

    // Files: the BG's path and its x/y offset in 1280x720 logical units, beside the thumbnail DrawMetadata draws.
    const float x1 = columns.lefts[1], w1 = columns.widths[1];
    const float bgTop = columns.top + HeadingRoom + RowStep * 2;
    const float bgLeft = x1 + ThumbnailRoom, bgWidth = w1 - ThumbnailRoom, halfBg = (bgWidth - FieldGap) * .5F;
    ids.background = field(FieldIn(bgLeft, bgTop, bgWidth), std::wstring(catalog.Get("Editor.backgroundFile")),
                           TextValue([](auto &d, const auto &value) { d.backgroundFile = std::filesystem::path(Wide(value)); }),
                           false);
    ids.backgroundX = field(FieldIn(bgLeft, bgTop + RowStep, halfBg), L"x",
                            NumberValue([](auto &d, double value) { d.backgroundOffsetX = value; }), true);
    ids.backgroundY = field(FieldIn(bgLeft + halfBg + FieldGap, bgTop + RowStep, halfBg), L"y",
                            NumberValue([](auto &d, double value) { d.backgroundOffsetY = value; }), true);

    // Hit sounds: the button under the rows edits the table in the Windows text editor (it has many lines).
    const float x2 = columns.lefts[2], w2 = columns.widths[2];
    // An empty table still takes a row: DrawMetadata writes its — there.
    const auto soundRows = static_cast<float>(std::max<std::size_t>(shape.hitSounds, 1));
    const float tableTop = columns.top + HeadingRoom + SoundStep * soundRows + TableGap;
    static_cast<void>(form.Button({x2, tableTop, std::min(w2, TableWidth), TableHeight}, std::wstring(text.hitSoundTable),
                                  [&state, &catalog] {
                                      const auto &labels = Editor(catalog);
                                      const auto edited = EditText(labels.hitSoundTable.data(), SoundTable(state), labels);
                                      if (!edited)
                                          return;
                                      const auto parsed = ChartParser{}.ParseEffect("[HitSounds]\n" + *edited);
                                      if (!parsed.Succeeded())
                                      {
                                          state.ReportRefusal(EditError{"Invalid YME hit sound table."});
                                          return;
                                      }
                                      auto effects = state.Document().Effects();
                                      effects.hitSounds = parsed.document.hitSounds;
                                      if (state.ReportRefusal(state.Replace(state.Document().Pattern(), std::move(effects))))
                                          return;
                                      state.RequestRebuild();
                                  }));
    return {shape, std::move(ids)};
}
