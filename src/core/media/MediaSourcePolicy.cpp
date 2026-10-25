#include "media/MediaSourcePolicy.h"

#include <algorithm>
#include <set>

namespace
{
    bool IsDiscoveredKey(std::wstring_view key) noexcept
    {
        return key.size() > lrp::media::kDiscoveredSourceKeyPrefix.size() &&
            key.substr(0, lrp::media::kDiscoveredSourceKeyPrefix.size()) == lrp::media::kDiscoveredSourceKeyPrefix;
    }

    lrp::media::DiscoveredMediaSource* FindMutable(lrp::media::MediaSourcePreferences& preferences, std::wstring_view key)
    {
        for (auto& source : preferences.discovered)
        {
            if (source.key == key)
                return &source;
        }
        return nullptr;
    }
}

namespace lrp::media
{
    bool IsCatalogSourceEnabled(const MediaSourcePreferences& preferences, std::wstring_view key)
    {
        auto it = preferences.catalogEnabled.find(std::wstring(key));
        return it == preferences.catalogEnabled.end() ? true : it->second;
    }

    void SetCatalogSourceEnabled(MediaSourcePreferences& preferences, std::wstring_view key, bool enabled)
    {
        if (!FindCatalogEntry(key))
            return;

        // Enabled is the default, so it is represented by the absence of an override.
        if (enabled)
            preferences.catalogEnabled.erase(std::wstring(key));
        else
            preferences.catalogEnabled[std::wstring(key)] = false;
    }

    void SetAllCatalogSourcesEnabled(MediaSourcePreferences& preferences, bool enabled)
    {
        for (const auto& entry : MediaCatalog())
            SetCatalogSourceEnabled(preferences, entry.key, enabled);
    }

    const DiscoveredMediaSource* FindDiscoveredSource(const MediaSourcePreferences& preferences, std::wstring_view key)
    {
        for (const auto& source : preferences.discovered)
        {
            if (source.key == key)
                return &source;
        }
        return nullptr;
    }

    bool SetDiscoveredSourceEnabled(MediaSourcePreferences& preferences, std::wstring_view key, bool enabled)
    {
        auto source = FindMutable(preferences, key);
        if (!source || source->enabled == enabled)
            return false;

        source->enabled = enabled;
        return true;
    }

    bool ForgetDiscoveredSource(MediaSourcePreferences& preferences, std::wstring_view key)
    {
        auto it = std::find_if(preferences.discovered.begin(), preferences.discovered.end(),
            [key](const DiscoveredMediaSource& source) { return source.key == key; });
        if (it == preferences.discovered.end())
            return false;

        preferences.discovered.erase(it);
        return true;
    }

    bool RecordDiscoveredSource(MediaSourcePreferences& preferences, const MediaSourceIdentity& identity, int64_t nowUnixSeconds)
    {
        if (identity.isBrowser || identity.catalogEntry || !IsDiscoveredKey(identity.sourceKey))
            return false;

        // Keys are re-derived from the stored app id on load, so an id that would have to be
        // truncated could not round-trip; such pathological ids are never recorded.
        if (identity.appUserModelId.size() > kMaxDiscoveredAppIdLength)
            return false;

        if (FindDiscoveredSource(preferences, identity.sourceKey))
            return false;

        if (preferences.discovered.size() >= kMaxDiscoveredSources)
        {
            // Evict the oldest entry the user never enabled; if every entry is enabled,
            // the user has curated this list deliberately and nothing is evicted.
            auto oldestDisabled = preferences.discovered.end();
            for (auto it = preferences.discovered.begin(); it != preferences.discovered.end(); ++it)
            {
                if (it->enabled)
                    continue;
                if (oldestDisabled == preferences.discovered.end() || it->firstSeenUnixSeconds < oldestDisabled->firstSeenUnixSeconds)
                    oldestDisabled = it;
            }

            if (oldestDisabled == preferences.discovered.end())
                return false;

            preferences.discovered.erase(oldestDisabled);
        }

        DiscoveredMediaSource source;
        source.key = identity.sourceKey;
        source.displayName = identity.displayName.substr(0, kMaxDiscoveredDisplayNameLength);
        source.appUserModelId = identity.appUserModelId;
        source.enabled = false;
        source.firstSeenUnixSeconds = nowUnixSeconds;
        preferences.discovered.push_back(std::move(source));
        return true;
    }

    SourceVerdict EvaluateDesktopSource(const MediaSourcePreferences& preferences, const MediaSourceIdentity& identity)
    {
        if (identity.isBrowser)
            return SourceVerdict::BrowserNeedsHint;

        if (identity.catalogEntry)
        {
            return IsCatalogSourceEnabled(preferences, identity.catalogEntry->key)
                ? SourceVerdict::Allowed
                : SourceVerdict::CatalogDisabled;
        }

        if (identity.sourceKey.empty())
            return SourceVerdict::UnknownSource;

        auto discovered = FindDiscoveredSource(preferences, identity.sourceKey);
        return (discovered && discovered->enabled) ? SourceVerdict::Allowed : SourceVerdict::DiscoveredDisabled;
    }

    SourceVerdict EvaluateBrowserSite(const MediaSourcePreferences& preferences, std::wstring_view siteKey)
    {
        auto entry = FindCatalogEntryForSite(siteKey);
        if (!entry)
            return SourceVerdict::BrowserSiteUnknown;

        return IsCatalogSourceEnabled(preferences, entry->key) ? SourceVerdict::Allowed : SourceVerdict::BrowserSiteDisabled;
    }

    void SanitizeMediaSourcePreferences(MediaSourcePreferences& preferences)
    {
        for (auto it = preferences.catalogEnabled.begin(); it != preferences.catalogEnabled.end();)
        {
            // Only explicit "off" choices for known sources are meaningful.
            if (!FindCatalogEntry(it->first) || it->second)
                it = preferences.catalogEnabled.erase(it);
            else
                ++it;
        }

        std::set<std::wstring> seen;
        std::vector<DiscoveredMediaSource> kept;
        kept.reserve((std::min)(preferences.discovered.size(), kMaxDiscoveredSources));
        for (auto& source : preferences.discovered)
        {
            if (kept.size() >= kMaxDiscoveredSources)
                break;

            if (source.appUserModelId.empty() || source.appUserModelId.size() > kMaxDiscoveredAppIdLength)
                continue;

            // The key is re-derived from the app id so a hand-edited file cannot point an
            // entry at a catalog source or a browser.
            auto identity = IdentifyMediaSource(source.appUserModelId);
            if (identity.isBrowser || identity.catalogEntry || !IsDiscoveredKey(identity.sourceKey))
                continue;
            if (!seen.insert(identity.sourceKey).second)
                continue;

            source.key = identity.sourceKey;
            if (source.displayName.empty())
                source.displayName = identity.displayName;
            if (source.displayName.size() > kMaxDiscoveredDisplayNameLength)
                source.displayName.resize(kMaxDiscoveredDisplayNameLength);
            if (source.firstSeenUnixSeconds < 0)
                source.firstSeenUnixSeconds = 0;

            kept.push_back(std::move(source));
        }

        preferences.discovered = std::move(kept);
    }
}
