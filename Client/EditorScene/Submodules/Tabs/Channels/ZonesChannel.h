#pragma once
#include "BundleChannel.h"
#include <array>

// Zones: Syncopation, Highlight and bar lines, each an On/Off state with its own line of the graph and of the head.
class ZonesChannel final : public BundleChannel
{
  public:
    ZonesChannel(EditorView &view, EditorWorkspace &state, TextCatalog &texts) noexcept;
    // A head line shows its zone's square instead of a value.
    [[nodiscard]] std::wstring HeadValue(MusicalPosition, std::size_t) const override { return {}; }
    void DeclareHead(EditorForm &heads, PhantomCore::Rect row) override;
    void ShowHead(EditorForm &heads, MusicalPosition cursor) override;

  protected:
    void DrawLine(const ComposeGraph &band, std::size_t index) override;

  private:
    std::array<EditorForm::Id, 3> squares_{};
};
