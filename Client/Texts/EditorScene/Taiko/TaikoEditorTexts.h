#pragma once
#include "Texts/TextCatalog.h"
#include <array>
#include <string_view>

struct TaikoEditorTextSet
{
    std::array<std::wstring_view, 2> selectTools;
    std::array<std::wstring_view, 13> toolVariants;
    std::wstring_view effectsHelp;
    std::wstring_view don;
    std::wstring_view kat;
    std::wstring_view donSound;
    std::wstring_view katSound;
    std::wstring_view hits;
    std::wstring_view tickInterval;
    std::wstring_view beats;
    std::wstring_view hitCount, autoHits, tickDivision, hitSound, speed;
};
TaikoEditorTextSet TaikoEditor(const TextCatalog &texts);
