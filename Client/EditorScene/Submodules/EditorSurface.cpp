#include "EditorSurface.h"
#include "App/AssetPaths.h"
#include "Presentation/BackgroundLayout.h"
#include "Presentation/SkinVisualComponent.h"
#include <algorithm>
#include <utility>
#include <variant>

using namespace PhantomCore;

namespace
{
    // A line of text's height over its size.
    constexpr float LineShare = 1.36F;
} // namespace

void EditorSurface::Attach(ScreenVisual2DManager &visuals, Visual2DNode &node)
{
    visuals_ = visuals;
    stage_.Attach(node.AddComponent<EditorVisual>());
}

void EditorSurface::Detach() noexcept
{
    // Nothing draws the images once the packets are gone.
    stage_.Begin();
    stage_.Detach();
    texts_.Clear();
    drawing_.clear();
    shown_.clear();
    visuals_.Reset();
}

void EditorSurface::SetSpace(const Size size, const float pixelScale)
{
    space_ = size;
    pixelScale_ = pixelScale;
}

void EditorSurface::Begin()
{
    drawing_.clear();
    stage_.Begin();
}

void EditorSurface::ForgetImage(const std::filesystem::path &path)
{
    std::erase_if(shown_, [&path](const DrawnImage &drawn) { return drawn.path == path; });
}

void EditorSurface::End()
{
    // The new packets replace the shown ones, so the images only the shown redraw drew are released now. A swap keeps
    // both lists' storage for the next redraw.
    shown_.swap(drawing_);
    drawing_.clear();
    stage_.Finish();
    texts_.EndBuild();
}

Rect EditorSurface::ToNode(const Rect r) const noexcept
{
    return {r.x - space_.width * .5F, space_.height * .5F - r.y - r.height, r.width, r.height};
}

void EditorSurface::Box(const Rect r, const Color color, const float radius)
{
    stage_.Visual().AddRectangle(ToNode(r), color, radius);
}

void EditorSurface::Text(const Rect r, std::wstring text, const float size, const Color color)
{
    DrawPacket packet{};
    packet.bounds = ToNode(r);
    packet.color = color;
    packet.content = TextPacket{texts_.Get(text, {size, TextAlignment::Leading, 600, false})};
    stage_.Visual().AddPacket(std::move(packet));
}

TextContentHandle EditorSurface::SharedText(const std::wstring_view text, const EditorTextStyle &style)
{
    return texts_.Get(text, {style.size, style.alignment, style.weight, style.number});
}

void EditorSurface::Label(const Rect r, std::wstring text, const EditorTextStyle &style)
{
    // Captions are laid out from the top of their box; centre one line in the rectangle.
    const float line = style.size * LineShare;
    DrawPacket packet{};
    packet.bounds = ToNode({r.x, r.y + (r.height - line) * .5F, r.width, line});
    packet.color = style.color;
    packet.content = TextPacket{SharedText(text, style)};
    stage_.Visual().AddPacket(std::move(packet));
}

void EditorSurface::Icon(const Rect r, const std::wstring_view name, const Color tint)
{
    Image(r, Common(*skin_, L"Icons." + std::wstring(name)), tint);
}

void EditorSurface::Region(const Rect r, std::function<void()> action)
{
    Control(r, [action = std::move(action)](const EditorActionContext &) { action(); });
}

void EditorSurface::Image(const Rect r, const std::filesystem::path &path, const Color tint)
{
    // A skin image that does not decode in a user skin shows the Default Skin's image of the same name; without
    // either the box stays empty (the game log names the file).
    if (const ImageHandle image = LeaseSkin(path))
        DrawImage(r, image, tint);
}

void EditorSurface::TurnedImage(const Rect r, const std::filesystem::path &path, const Color tint,
                                const std::uint8_t quarterTurns)
{
    if (const ImageHandle image = LeaseSkin(path))
        DrawImage(r, image, tint, quarterTurns);
}

std::optional<Size> EditorSurface::SkinImageSize(const std::filesystem::path &path)
{
    // The lease is the redraw's, as for the image drawn with this size.
    const ImageHandle image = LeaseSkin(path);
    return image ? visuals_->GetImageSize(image) : std::nullopt;
}

void EditorSurface::DrawImage(const Rect r, const ImageHandle image, const Color tint, const std::uint8_t quarterTurns)
{
    DrawPacket packet{};
    packet.bounds = ToNode(r);
    packet.color = tint;
    ImagePacket picture{image};
    picture.quarterTurns = quarterTurns;
    packet.content = picture;
    stage_.Visual().AddPacket(std::move(packet));
}

void EditorSurface::CoveredThumbnail(const Rect r, const std::filesystem::path &path, const Point offset,
                                     const Color tint)
{
    // Read just large enough for the box on screen; a larger window reads it again at the next size step. A BG file
    // that does not decode leaves its place empty (the game log names the file): the rest of the screen stays.
    const ImageHandle image = Lease(path, ImageFitFor({r.width, r.height}, PixelScale()));
    if (!image)
        return;
    const auto size = visuals_->GetImageSize(image);
    // An image without a size (a renderer that reports none) fills the box, as Image does.
    const auto crop = size ? CropChartBackground(r, size, offset) : std::optional{ChartBackgroundCrop{r}};
    if (!crop)
        return;
    DrawPacket packet{};
    packet.bounds = ToNode(crop->bounds);
    packet.color = tint;
    ImagePacket picture{image};
    picture.uvScale = crop->uvScale;
    picture.uvOffset = crop->uvOffset;
    packet.content = picture;
    stage_.Visual().AddPacket(std::move(packet));
}

const EditorSurface::DrawnImage *EditorSurface::Find(const std::vector<DrawnImage> &images,
                                                     const std::filesystem::path &path, const std::uint32_t step)
{
    const auto found =
        std::ranges::find_if(images, [&](const DrawnImage &drawn) { return drawn.step == step && drawn.path == path; });
    return found == images.end() ? nullptr : &*found;
}

ImageHandle EditorSurface::Lease(const std::filesystem::path &path, const ImageFit fit)
{
    const std::uint32_t step = ImageFitStep(fit);
    if (const DrawnImage *const drawn = Find(drawing_, path, step))
        return drawn->image.Get();
    // The shown redraw's lease of the same image ends only after this one is taken (End), so it stays loaded. A file
    // that does not decode leases nothing: its place stays empty for this redraw.
    auto leased = visuals_->TryLeaseImage(path, fit);
    auto *const image = std::get_if<ImageLease>(&leased);
    drawing_.push_back({path, step, image != nullptr ? std::move(*image) : ImageLease{}});
    return drawing_.back().image.Get();
}

ImageHandle EditorSurface::LeaseSkin(const std::filesystem::path &path)
{
    if (const DrawnImage *const drawn = Find(drawing_, path, 0))
        return drawn->image.Get();
    // A skin image the shown redraw could not load is not read (nor logged) again by every redraw after it.
    const DrawnImage *const shown = Find(shown_, path, 0);
    ImageLease lease = shown != nullptr && !shown->image ? ImageLease{} : LeaseSkinImage(*visuals_, *skin_, path);
    drawing_.push_back({path, 0, std::move(lease)});
    return drawing_.back().image.Get();
}
