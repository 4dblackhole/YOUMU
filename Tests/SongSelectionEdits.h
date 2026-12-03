#pragma once
#include "GameScene/MusicSelectScene/Submodules/SongSelectionState.h"

// How tests set up a SongSelectionState: each edit goes through the state's own functions.
template <class Edit> void EditCatalog(SongSelectionState &state, const Edit &edit)
{
    const bool loading = state.CatalogLoading();
    auto catalog = state.Catalog();
    edit(catalog);
    state.FinishCatalog(std::move(catalog));
    state.SetCatalogLoading(loading);
}
template <class Edit> void EditFilter(SongSelectionState &state, const Edit &edit)
{
    auto filter = state.Filter();
    edit(filter);
    state.SetFilter(std::move(filter));
}
template <class Edit> void EditPlayOptions(SongSelectionState &state, const Edit &edit)
{
    auto options = state.CurrentPlayOptions();
    edit(options);
    state.SetPlayOptions(std::move(options));
}
