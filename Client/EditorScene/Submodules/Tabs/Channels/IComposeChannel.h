#pragma once
#include "../../EditorTimeAxis.h"
#include "PhantomCore.h"
#include <string>
#include <string_view>

// The time axis the realtime channel rows share in one build, between the heads and the content's right edge.
struct ComposeLane
{
    EditorTimeAxis axis;
    float left{}, right{};
    [[nodiscard]] bool Visible(float x, float margin) const noexcept
    {
        return x >= left - margin && x <= right + margin;
    }
};

// One Compose channel (editor_layout::Channel): its head value, its row on the realtime time axis and the
// right panel that edits it. The Compose tab keeps one per channel and draws them in channel order.
class IComposeChannel
{
  public:
    virtual ~IComposeChannel() = default;
    // Text key of the head caption and the panel title.
    [[nodiscard]] virtual std::string_view CaptionKey() const noexcept = 0;
    // The value beside the caption in the channel head; `cursor` is the cursor's position.
    [[nodiscard]] virtual std::wstring HeadValue(MusicalPosition cursor) const = 0;
    // The head row left of the time axis.
    virtual void DrawHead(MusicalPosition cursor) = 0;
    // The channel's row on the realtime time axis.
    virtual void DrawLane(const ComposeLane &lane) = 0;
    // The open panel's body under its header.
    virtual void DrawPanel(PhantomCore::Rect body) = 0;
};
