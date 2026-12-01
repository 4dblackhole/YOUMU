#pragma once
#include "IResultView.h"
#include "App/SkinSetSelection.h"
#include "Presentation/UiFonts.h"
#include "Mode/Results/IPlayResult.h"
#include "Texts/TextCatalog.h"
#include <memory>
std::unique_ptr<IResultView> CreateResultView(const IPlayResult &result,
                                              PhantomCore::ScreenVisual2DManager &visuals,
                                              const TextCatalog &texts, const SkinSetSelection &skin,
                                              const UiFonts &fonts, ResultViewContext context = {});
