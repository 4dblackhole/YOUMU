#pragma once
#include "../EditorRevisions.h"
#include "EditorFormTab.h"
#include <map>
#include <tuple>
#include <utility>

// Audio: music waveform, music FFT spectrogram and expected-hit spectrogram on one time axis, with the
// metronome, visible range and pattern offset controls (the tab's form, shown again only when the transport, the
// document, the language or the width changed). Spectrum tiles are retained nodes above the surface.
class EditorAudioTab final : public EditorFormTab
{
  public:
    EditorAudioTab(EditorView &view, EditorWorkspace &state, TextCatalog &texts,
                   PhantomCore::ScreenVisual2DManager &manager) noexcept
        : EditorFormTab(view, state, texts), visuals(manager)
    {
    }
    [[nodiscard]] std::string_view CaptionKey() const noexcept override { return "Editor.tabs.1"; }
    void Initialize(PhantomCore::Visual2DNode &editorNode) override;
    void Shutdown() noexcept override;
    void Resize() override;
    void Show(bool current) override;
    void Build() override;
    void BuildFailed() noexcept override;
    void SyncInput(bool usable) override;
    void Wheel(int direction, std::optional<PhantomCore::Point> point, bool control) override;

  private:
    // The tool row's controls, declared once at Initialize.
    struct Tools
    {
        EditorForm::Id metronome, zoomOut, window, zoomIn, offsetCaption, offsetDecrease, offset, offsetIncrease;
    };
    void DeclareTools();
    void ShowTools();
    void LayoutAudioTracks();
    void UpdateAudioTiles(double begin, double minimumHz, double maximumHz, double longestSound);
    void PrepareAudioTrack(std::size_t track, PhantomCore::Rect rect, std::int64_t first, std::int64_t last,
                           bool invalidate);
    void UpdateWaveformColumns(double begin, std::size_t columns);
    void DrawAudioWaveform(const std::vector<WaveformPeak> &columns);
    void DrawAudioTimeRuler(double begin);
    void DrawAudioAlignment(double begin);
    void InitializeAudioSelection();
    void UpdateAudioSelection(PhantomCore::Visual2DNode &, const PhantomCore::PointerEvent &);
    void DrawAudioSelection(double begin);
    void DrawAudioSpectrum(std::size_t track, double minimumHz, double maximumHz);

    // Whether the last build showed this tab (Show); its pointer input works only then.
    bool shown_{};
    Tools tools_{};
    // The metronome and the range are the transport's; the offset is the document's.
    EditorRevisionWatch toolsWatch_{EditorChange::Transport, EditorChange::Document};

    // The game's screen manager, which outlives every scene and so this tab.
    PhantomCore::ScreenVisual2DManager &visuals;
    // The nodes below are owned by EditorView's canvas; Shutdown clears them before the view resets it.
    PhantomCore::Visual2DNode *node{};
    // Each node's pointer receiver calls back into this tab. The tab outlives them: EditorView declares its
    // canvas after tabs_, so the canvas and its nodes are destroyed first (Shutdown resets it earlier still).
    std::array<PhantomCore::Visual2DNode *, 3> audioSelectionNodes_{};
    // A drag across the tracks: its anchor, and the time mapping frozen at the press so playback cannot move it.
    struct SelectionDrag
    {
        RhythmTime anchor;
        double viewBegin, viewWindow;
    };
    std::optional<SelectionDrag> selectionDrag_;
    // Waveform, music spectrum and expected-hit spectrum.
    std::array<PhantomCore::Rect, 3> audioTracks_{};
    // What the shown tiles and waveform columns were built from; any change rebuilds them.
    struct AudioColumnsKey
    {
        double window, minimumHz, maximumHz;
        std::uint64_t analysisRevision;
        std::size_t columns, bands;
        // The document and edit the expected-hit tiles were built from.
        EditorDocumentKey document;
        bool operator==(const AudioColumnsKey &) const = default;
    };
    std::optional<AudioColumnsKey> audioColumnsKey_;
    std::vector<WaveformPeak> musicColumns_;
    // The tile requests of the last build; refilled by every build so its capacity is kept.
    std::vector<EditorSpectrumRequest> spectrumRequests_;
    // A pixel image of the renderer, released when its tile drops or replaces it.
    class SpectrumImage final
    {
      public:
        SpectrumImage() noexcept = default;
        SpectrumImage(PhantomCore::ScreenVisual2DManager &visuals, PhantomCore::ImageHandle image) noexcept
            : visuals_(image ? &visuals : nullptr), image_(image)
        {
        }
        SpectrumImage(SpectrumImage &&other) noexcept
            : visuals_(std::exchange(other.visuals_, nullptr)), image_(std::exchange(other.image_, {}))
        {
        }
        SpectrumImage &operator=(SpectrumImage &&other) noexcept
        {
            if (this != &other)
            {
                Reset();
                visuals_ = std::exchange(other.visuals_, nullptr);
                image_ = std::exchange(other.image_, {});
            }
            return *this;
        }
        ~SpectrumImage() { Reset(); }
        void Reset() noexcept
        {
            if (visuals_)
                visuals_->ReleaseImage(image_);
            visuals_ = nullptr;
            image_ = {};
        }
        [[nodiscard]] PhantomCore::ImageHandle Get() const noexcept { return image_; }
        explicit operator bool() const noexcept { return static_cast<bool>(image_); }

      private:
        // The game's screen manager, which outlives the tab; set only while an image is held.
        PhantomCore::ScreenVisual2DManager *visuals_{};
        PhantomCore::ImageHandle image_{};
    };
    struct AudioTile
    {
        // A child of the track root, removed when the tile is dropped.
        PhantomCore::Visual2DNode *node{};
        // Shared with the analysis controller's tile cache; the tile keeps drawing it after the cache evicts it.
        std::shared_ptr<const SpectrumTile> detail;
        // Levels on screen (overview or detail) and the texture holding them; rectangles when it is empty.
        // The detail levels are shared like `detail`; an overview tile is this tile's only.
        std::shared_ptr<const SpectrumTile> levels;
        SpectrumImage image;
    };
    void ShowSpectrumTile(AudioTile &, std::shared_ptr<const SpectrumTile> levels, PhantomCore::Rect rect,
                          std::size_t visibleColumns);
    [[nodiscard]] bool CanRetrySpectrumImage(const AudioTile &) const noexcept;
    // Set when the renderer has no pixel images; tiles then always draw rectangles.
    bool spectrumImagesUnsupported_{};
    // Set for the rest of a frame once every pixel image slot is taken.
    bool spectrumImagesFull_{};
    // Track roots under `node` and the visual components on their rulers, owned by the canvas like `node`.
    std::array<PhantomCore::Visual2DNode *, 2> audioRoots_{};
    std::array<EditorVisual *, 2> audioOverlays_{};
    std::array<std::map<std::int64_t, AudioTile>, 2> audioTiles_;
};
