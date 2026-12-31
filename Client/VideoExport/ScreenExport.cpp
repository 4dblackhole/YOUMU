#include "VideoExport/ScreenExport.h"

#include "Presentation/NodeParts.h"
#include "Presentation/UiCanvas.h"
#include "VideoExport/ExportNotice.h"

#include <utility>

using namespace PhantomCore;

namespace
{
    // Order of the question's buttons: Stay (Esc) then Leave (Enter).
    constexpr std::size_t LeaveButton = 1;
    // Above every Canvas of a screen and below the volume meters and the toasts.
    constexpr std::uint32_t QuestionOrder = 1000;
} // namespace

ScreenExport::ScreenExport(ScreenVisual2DManager &visuals, const TextCatalog &texts, const SkinSetSelection &skin,
                           const UiTheme &theme, const Borrowed<ToastStack> toasts)
    : visuals_(visuals), texts_(texts), skin_(skin), theme_(theme), toasts_(toasts)
{
}

void ScreenExport::Initialize(const EngineServices &services) noexcept
{
    services_ = Borrowed<const EngineServices>(services);
}

void ScreenExport::Shutdown() noexcept
{
    CloseQuestion();
    export_.reset();
    services_.Reset();
}

void ScreenExport::Start(const ReplayExport::Source &source, std::unique_ptr<IExportedPlay> play)
{
    if (export_ || services_->offscreen == nullptr)
        return;
    export_ = std::make_unique<ReplayExport>(source, std::move(play), *services_);
}

void ScreenExport::Update()
{
    if (!export_)
        return;
    const auto end = export_->Update();
    if (!end)
        return;
    if (toasts_)
        toasts_->Show(ExportToast(*end, *texts_, export_->Folder()));
    Stop();
}

void ScreenExport::Stop()
{
    // Nothing is lost by leaving any more.
    CloseQuestion();
    if (export_)
        export_->Cancel();
    export_.reset();
}

std::optional<double> ScreenExport::Progress() const noexcept
{
    return export_ ? std::optional(export_->Progress()) : std::nullopt;
}

void ScreenExport::Ask()
{
    canvas_ = visuals_->CreateOwnedCanvas({ui_canvas::ReferenceSize, CanvasScaleMode::FixedHeight, {}, QuestionOrder, true});
    alert_.emplace(ui_node::RequireCanvas(canvas_), *skin_, *theme_, visuals_.Get());
    alert_->Show({AlertKind::Warning, std::wstring(texts_->Get("VideoExport.leaveTitle")),
                  std::wstring(texts_->Get("VideoExport.leaveMessage")), {},
                  {{std::wstring(texts_->Get("VideoExport.stay")), false, false, true},
                   {std::wstring(texts_->Get("VideoExport.leave")), true}}});
}

std::optional<bool> ScreenExport::Answer(const InputState &input)
{
    const auto window = services_->window->ClientSize();
    const auto button = AnswerAlert(*alert_, *canvas_.Get(), alertInput_,
                                    {static_cast<float>(window.width), static_cast<float>(window.height)}, input);
    if (!button)
        return std::nullopt;
    CloseQuestion();
    return *button == LeaveButton;
}

void ScreenExport::CloseQuestion() noexcept
{
    if (auto *const canvas = canvas_.Get())
        alertInput_.Reset(*canvas);
    alert_.reset();
    canvas_.Reset();
}
