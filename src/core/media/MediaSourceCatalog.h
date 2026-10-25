#pragma once

#include <span>
#include <string>
#include <string_view>

namespace lrp::media
{
    enum class MediaKind
    {
        Music,
        Video
    };

    // One curated player or streaming service the app knows how to present.
    // A service can be reachable as a desktop app (matched by its Windows media
    // session app id), as a website (matched by the browser extension's siteKey),
    // or both; a single toggle covers every way it is reached.
    struct MediaCatalogEntry
    {
        std::wstring_view key;              // stable settings key, e.g. L"spotify"
        std::wstring_view displayName;      // shown in the UI and on Discord
        std::wstring_view extensionSiteKey; // browser extension siteKey; empty when desktop-only
        MediaKind kind;
        std::string_view assetKey;          // Discord art asset for the source icon
        std::span<const std::wstring_view> appIdTokens; // substrings of the normalized app id
    };

    // Who produced a Windows media session.
    struct MediaSourceIdentity
    {
        std::wstring appUserModelId;   // raw SourceAppUserModelId
        std::wstring normalizedAppId;  // lowercased, path and ".exe" stripped
        // Catalog key for curated sources, "app:<normalizedAppId>" for any other
        // desktop app, empty for browsers (a browser is never the source; the site is).
        std::wstring sourceKey;
        std::wstring displayName;
        bool isBrowser{ false };
        const MediaCatalogEntry* catalogEntry{ nullptr };
    };

    inline constexpr std::wstring_view kDiscoveredSourceKeyPrefix = L"app:";

    [[nodiscard]] std::span<const MediaCatalogEntry> MediaCatalog() noexcept;
    [[nodiscard]] const MediaCatalogEntry* FindCatalogEntry(std::wstring_view key) noexcept;
    [[nodiscard]] const MediaCatalogEntry* FindCatalogEntryForSite(std::wstring_view siteKey);

    [[nodiscard]] std::wstring NormalizeAppUserModelId(std::wstring_view appUserModelId);
    [[nodiscard]] MediaSourceIdentity IdentifyMediaSource(std::wstring_view appUserModelId);

    // Discord asset key for a source key; generic "music" when the source has no curated art.
    [[nodiscard]] std::string AssetKeyForSource(std::wstring_view sourceKey);
}
