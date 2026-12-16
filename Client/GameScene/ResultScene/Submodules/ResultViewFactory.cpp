#include "ResultViewFactory.h"
#include "Taiko/TaikoResultView.h"
#include "Contract/ContractFailure.h"
using namespace PhantomCore;

std::unique_ptr<IResultView> CreateResultView(const IPlayResult &result,
                                              ScreenVisual2DManager &visuals,
                                              const TextCatalog &texts, const SkinSetSelection &skin,
                                              const UiTheme &theme, ResultViewContext context)
{
    if (const auto *taiko = dynamic_cast<const TaikoPlayResult *>(&result))
        return std::make_unique<TaikoResultView>(*taiko, visuals, texts, skin, theme, std::move(context));
    FailContract("A result mode has no result view: " + std::string(result.ModeId()));
}
