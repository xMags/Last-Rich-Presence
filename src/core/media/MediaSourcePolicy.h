#pragma once

#include "media/MediaSourceCatalog.h"

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace lrp::media
{
    // A desktop media app that is not in the curated catalog. It appears in the
    // "Discovered apps" list the first time it plays something and stays hidden
    // from Discord until the user enables it.
    struct DiscoveredMediaSource
    {
        std::wstring key;            // "app:<normalized app id>"
        std::wstring displayName;
        std::wstring appUserModelId; // as reported by Windows, for the UI and debugging
        bool enabled{ false };
        int64_t firstSeenUnixSeconds{ 0 };

        bool operator==(const DiscoveredMediaSource&) const = default;
    };

    // The user's allowlist. Catalog sources default to enabled, so only explicit
    // choices are stored; discovered sources default to disabled.
    struct MediaSourcePreferences
    {
        std::map<std::wstring, bool> catalogEnabled;
        std::vector<DiscoveredMediaSource> discovered;

        bool operator==(const MediaSourcePreferences&) const = default;
    };

    enum class SourceVerdict
    {
        Allowed,
        CatalogDisabled,      // curated source the user switched off
        DiscoveredDisabled,   // discovered app that has not been enabled
        BrowserNeedsHint,     // browser session with no matching extension hint
        BrowserSiteUnknown,   // extension reported a site this app does not support
        BrowserSiteDisabled,  // supported site the user switched off
        UnknownSource         // no usable app id
    };

    inline constexpr size_t kMaxDiscoveredSources = 40;
    inline constexpr size_t kMaxDiscoveredDisplayNameLength = 96;
    inline constexpr size_t kMaxDiscoveredAppIdLength = 256;

    [[nodiscard]] bool IsCatalogSourceEnabled(const MediaSourcePreferences& preferences, std::wstring_view key);
    void SetCatalogSourceEnabled(MediaSourcePreferences& preferences, std::wstring_view key, bool enabled);
    void SetAllCatalogSourcesEnabled(MediaSourcePreferences& preferences, bool enabled);

    [[nodiscard]] const DiscoveredMediaSource* FindDiscoveredSource(const MediaSourcePreferences& preferences, std::wstring_view key);
    bool SetDiscoveredSourceEnabled(MediaSourcePreferences& preferences, std::wstring_view key, bool enabled);
    bool ForgetDiscoveredSource(MediaSourcePreferences& preferences, std::wstring_view key);

    // Adds a desktop source that is neither curated nor already known. When the list
    // is full the oldest disabled entry makes room; enabled entries are never evicted.
    // Returns true when the preferences changed.
    bool RecordDiscoveredSource(
        MediaSourcePreferences& preferences,
        const MediaSourceIdentity& identity,
        int64_t nowUnixSeconds);

    [[nodiscard]] SourceVerdict EvaluateDesktopSource(const MediaSourcePreferences& preferences, const MediaSourceIdentity& identity);
    [[nodiscard]] SourceVerdict EvaluateBrowserSite(const MediaSourcePreferences& preferences, std::wstring_view siteKey);

    // Drops unknown catalog keys, malformed or duplicate discovered entries, caps lengths
    // and count. Preferences come from a user-editable file, so they are untrusted.
    void SanitizeMediaSourcePreferences(MediaSourcePreferences& preferences);
}
