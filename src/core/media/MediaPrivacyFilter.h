#pragma once

#include "media/BrowserHint.h"
#include "media/MediaInfo.h"

#include <string>
#include <vector>

namespace lrp::media
{
    // Second layer behind the source allowlist: even an allowed source is hidden when
    // its content matches one of these rules.
    enum class PrivacyVerdict
    {
        Visible,
        MessengerBlocked,  // messaging apps (voice notes, calls) never reach Discord
        BlockedTerm,       // matches a user-entered blocked app/site term
        SensitiveKeyword   // matches the built-in adult/NSFW keyword list
    };

    struct PrivacyFilterOptions
    {
        bool sensitiveKeywordFilter{ true };
        std::vector<std::wstring> blockedTerms;

        bool operator==(const PrivacyFilterOptions&) const = default;
    };

    [[nodiscard]] PrivacyVerdict EvaluatePrivacy(
        const MediaInfo& media,
        const BrowserHint* boundHint,
        const PrivacyFilterOptions& options);

    [[nodiscard]] bool IsBlockedMessengerMedia(const MediaInfo& info);
    [[nodiscard]] bool IsBlockedMessengerHint(const BrowserHint& hint);

    // Lowercased title/artist/album/source/service/reason text used for term matching.
    [[nodiscard]] std::wstring BuildMediaSearchBlob(const MediaInfo& info);

    // Case-insensitive substring match of any user term against a lowercased blob.
    [[nodiscard]] bool MatchesAnyBlockedTerm(const std::wstring& lowerBlob, const std::vector<std::wstring>& blockedTerms);

    // Built-in adult/NSFW keyword list matched against a lowercased blob.
    [[nodiscard]] bool ContainsSensitiveKeyword(const std::wstring& lowerBlob);
}
