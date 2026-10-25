#pragma once

#include "CreativeDetector.h"
#include "ProductiveDetector.h"

#include <string>

namespace lrp::logos
{
    // Bundled fallback logos (Assets\CreativeLogos, Assets\ProductiveLogos) used when the
    // running app's own icon cannot be read. Returns an empty path when none matches.
    [[nodiscard]] std::wstring TryFindCuratedCreativeLogoPath(const CreativeActivityInfo& info);
    [[nodiscard]] std::wstring TryFindCuratedProductiveLogoPath(const ProductiveActivityInfo& info);
}
