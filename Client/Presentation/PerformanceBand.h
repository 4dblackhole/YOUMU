#pragma once

#include "App/BuildConfiguration.h"
#include "PhantomCore.h"
#include "Presentation/UiFonts.h"
#include "Texts/TextCatalog.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// The F7 performance band (UI-02 common part): a navy band fixed to the bottom-right corner with a
// slanted left edge, reading "FPS 144 | UPS 1000". Names are faint captions and values italic
// numbers. Debug builds add the GPU draw calls per frame and the busiest frame of the sample.
// It sits on its own Canvas above every screen; the game toggles it with F7.
class PerformanceBand final
{
  public:
    static constexpr bool ShowsDrawCalls = build_configuration::IsDebug;
    static constexpr float Height = 24;

    // fonts, texts: the game client's (members declared before the band) or a test's; they outlive the band.
    PerformanceBand(const UiFonts &fonts, const TextCatalog &texts) noexcept : fonts_(fonts), texts_(texts) {}
    PerformanceBand(const PerformanceBand &) = delete;
    PerformanceBand &operator=(const PerformanceBand &) = delete;

    void Initialize(PhantomCore::ScreenVisual2DManager &visuals);
    void Shutdown() noexcept;
    void SetVisible(bool visible) noexcept;
    [[nodiscard]] bool IsVisible() const noexcept { return visible_; }
    // Takes a new measurement, which the next Update of a shown band writes; values read "—" until the first one.
    void Refresh(const PhantomCore::PerformanceStatistics &performance);
    // Writes a new measurement or language, and lays the band out again once the renderer has measured its text. A
    // hidden band does nothing.
    void Update();

    // The band's segments for tests: each name and its value, in order.
    struct Segment
    {
        std::wstring name, value;
        // A thin rule separates this segment from the one before it.
        bool separated{};
    };
    [[nodiscard]] const std::vector<Segment> &Segments() const noexcept { return segments_; }
    [[nodiscard]] PhantomCore::Visual2DNode *Band() const noexcept { return band_.Get(); }

  private:
    struct Parts
    {
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> name, value, rule;
    };
    void BuildSegments(const PhantomCore::PerformanceStatistics *performance);
    void Layout();

    PhantomCore::Borrowed<const UiFonts> fonts_;
    PhantomCore::Borrowed<const TextCatalog> texts_;
    PhantomCore::ScreenCanvasHandle canvas_;
    // These and parts_ hold nodes of canvas_, which owns them; Shutdown forgets them as it releases canvas_.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> band_, body_, slant_;
    std::vector<Segment> segments_;
    std::vector<Parts> parts_;
    // Empty until the engine's first sample arrives.
    std::optional<PhantomCore::PerformanceStatistics> last_;
    bool measured_{}; // last_ is not written yet.
    std::uint64_t textRevision_{};
    float laidOutWidth_{};
    bool visible_{};
};
