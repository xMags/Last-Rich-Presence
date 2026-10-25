#pragma once

#include "media/BrowserHint.h"
#include "media/MediaInfo.h"

#include <string>
#include <vector>

namespace lrp::media
{
    // Messaging apps (and their web clients) surface voice notes and calls as media
    // sessions; those must never reach Discord regardless of other settings.
    [[nodiscard]] bool IsBlockedMessengerMedia(const MediaInfo& info);
    [[nodiscard]] bool IsBlockedMessengerHint(const BrowserHint& hint);

    // Lowercased title/artist/album/source/service/reason text used for term matching.
    [[nodiscard]] std::wstring BuildMediaSearchBlob(const MediaInfo& info);

    // Case-insensitive substring match of any user term against a lowercased blob.
    [[nodiscard]] bool MatchesAnyBlockedTerm(const std::wstring& lowerBlob, const std::vector<std::wstring>& blockedTerms);

    // Built-in adult/NSFW keyword list matched against a lowercased blob.
    [[nodiscard]] bool ContainsSensitiveKeyword(const std::wstring& lowerBlob);

    // Source app or display name looks like a web browser.
    [[nodiscard]] bool IsBrowserContext(const MediaInfo& info);

    // Keyword filter plus the unknown-browser heuristic (strict mode hides every
    // browser session that is not a known service or confirmed by the extension).
    [[nodiscard]] bool IsSensitiveMedia(const MediaInfo& info, bool keywordFilterEnabled, bool strictBrowserPrivacy);
}
