#pragma once
#include "PhantomCore.h"
#include <vector>

// The lamp of a 100% play on a record row (UI-02.30): a white band that pale colours of the rainbow flow up through and
// that a white streak crosses, inside a thin edge that sets it off from the white plate. It is built over the row's
// status band, which shows the edge on the right; a copy of the band shows it on the left, and between them the band
// picture is drawn in thin slices from top to bottom, each in the colour of its place at this moment of the cycle.
class RecordPerfectLamp final
{
  public:
    // Seconds of one cycle: the colours flow once up the band and the streak crosses it twice.
    static constexpr double CycleSeconds = 1.2;
    // The names of the lamp's nodes under the row.
    static constexpr const char *EdgeName = "Status.Edge", *SliceName = "Status.Sheen";

    // `band` is the picture of the row's status band, which fills a row of `rowSize`.
    RecordPerfectLamp(PhantomCore::Visual2DNode &row, PhantomCore::ImageHandle band, PhantomCore::Float2 rowSize);
    // Shows the lamp at `turn` of its cycle, 0 to 1 and on from there.
    void Show(float turn);
    // The colour at `position` down the band (0 its top, 1 its bottom) at `turn` of the cycle.
    [[nodiscard]] static PhantomCore::Color ColorAt(float position, float turn) noexcept;

  private:
    // Nodes of the row, top slice first; the lamp ends before its row goes.
    std::vector<PhantomCore::Borrowed<PhantomCore::Visual2DNode>> slices_;
};
