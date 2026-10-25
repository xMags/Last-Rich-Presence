#include "settings/SettingsJsonCodec.h"

#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>

#include <algorithm>
#include <cmath>

namespace
{
    using winrt::Windows::Data::Json::JsonArray;
    using winrt::Windows::Data::Json::JsonObject;
    using winrt::Windows::Data::Json::JsonValue;
    using winrt::Windows::Data::Json::JsonValueType;

    constexpr wchar_t kMediaSourcesKey[] = L"MediaSources";
    constexpr size_t kMaxDiscoveredEntriesRead = 256;

    void InsertBool(JsonObject& root, const wchar_t* key, bool value)
    {
        root.Insert(key, JsonValue::CreateBooleanValue(value));
    }

    void InsertString(JsonObject& root, const wchar_t* key, const std::wstring& value)
    {
        root.Insert(key, JsonValue::CreateStringValue(value));
    }

    JsonObject SerializeMediaSources(const lrp::media::MediaSourcePreferences& sources)
    {
        JsonObject catalog;
        for (const auto& [key, enabled] : sources.catalogEnabled)
            catalog.Insert(key, JsonValue::CreateBooleanValue(enabled));

        JsonArray discovered;
        for (const auto& source : sources.discovered)
        {
            JsonObject entry;
            entry.Insert(L"appUserModelId", JsonValue::CreateStringValue(source.appUserModelId));
            entry.Insert(L"displayName", JsonValue::CreateStringValue(source.displayName));
            entry.Insert(L"enabled", JsonValue::CreateBooleanValue(source.enabled));
            entry.Insert(L"firstSeenUnixSeconds", JsonValue::CreateNumberValue(static_cast<double>(source.firstSeenUnixSeconds)));
            discovered.Append(entry);
        }

        JsonObject media;
        media.Insert(L"catalog", catalog);
        media.Insert(L"discovered", discovered);
        return media;
    }

    std::wstring ReadOptionalString(const JsonObject& object, const wchar_t* key)
    {
        auto value = object.TryLookup(key);
        if (!value || value.ValueType() != JsonValueType::String)
            return {};
        return std::wstring(value.GetString().c_str());
    }

    void ParseMediaSources(
        const JsonObject& media,
        lrp::media::MediaSourcePreferences& sources,
        std::vector<lrp::settings::SettingsIssue>& issues)
    {
        lrp::media::MediaSourcePreferences parsed;

        if (auto catalogValue = media.TryLookup(L"catalog"); catalogValue && catalogValue.ValueType() == JsonValueType::Object)
        {
            for (const auto& pair : catalogValue.GetObject())
            {
                if (pair.Value().ValueType() != JsonValueType::Boolean)
                {
                    issues.push_back({ L"MediaSources.catalog", L"Ignored a non-boolean source toggle." });
                    continue;
                }
                parsed.catalogEnabled[std::wstring(pair.Key().c_str())] = pair.Value().GetBoolean();
            }
        }

        if (auto discoveredValue = media.TryLookup(L"discovered"); discoveredValue && discoveredValue.ValueType() == JsonValueType::Array)
        {
            auto entries = discoveredValue.GetArray();
            const auto count = (std::min)(static_cast<size_t>(entries.Size()), kMaxDiscoveredEntriesRead);
            for (uint32_t index = 0; index < count; ++index)
            {
                auto entryValue = entries.GetAt(index);
                if (entryValue.ValueType() != JsonValueType::Object)
                    continue;

                auto entry = entryValue.GetObject();
                lrp::media::DiscoveredMediaSource source;
                source.appUserModelId = ReadOptionalString(entry, L"appUserModelId");
                source.displayName = ReadOptionalString(entry, L"displayName");

                if (auto enabled = entry.TryLookup(L"enabled"); enabled && enabled.ValueType() == JsonValueType::Boolean)
                    source.enabled = enabled.GetBoolean();

                if (auto seen = entry.TryLookup(L"firstSeenUnixSeconds"); seen && seen.ValueType() == JsonValueType::Number)
                {
                    const auto number = seen.GetNumber();
                    if (std::isfinite(number) && number >= 0.0 && number < 1e13)
                        source.firstSeenUnixSeconds = static_cast<int64_t>(number);
                }

                parsed.discovered.push_back(std::move(source));
            }
        }

        const auto before = parsed.discovered.size();
        lrp::media::SanitizeMediaSourcePreferences(parsed);
        if (parsed.discovered.size() != before)
            issues.push_back({ L"MediaSources.discovered", L"Dropped invalid or duplicate discovered apps." });

        sources = std::move(parsed);
    }

    lrp::settings::ImportedSettingMap BuildFlatValueMap(const JsonObject& root)
    {
        lrp::settings::ImportedSettingMap values;
        for (const auto& pair : root)
        {
            const auto key = std::wstring(pair.Key().c_str());
            const auto value = pair.Value();
            switch (value.ValueType())
            {
            case JsonValueType::Boolean:
                values[key] = value.GetBoolean();
                break;
            case JsonValueType::Number:
                values[key] = value.GetNumber();
                break;
            case JsonValueType::String:
                values[key] = std::wstring(value.GetString().c_str());
                break;
            default:
                values[key] = std::monostate{};
                break;
            }
        }
        return values;
    }
}

namespace lrp::settings
{
    std::wstring SerializeSettingsJson(const PersistedSettings& settings, std::wstring_view generatedAtUtc)
    {
        JsonObject root;
        root.Insert(L"schemaVersion", JsonValue::CreateNumberValue(kSettingsSchemaVersion));
        InsertString(root, L"generatedAtUtc", std::wstring(generatedAtUtc));

        const auto& media = settings.media;
        InsertBool(root, L"ShowTimestamps", media.showTimestamps);
        InsertBool(root, L"ShowSourceApp", media.showSource);
        InsertBool(root, L"SourceDebugMode", media.sourceDebugMode);
        InsertBool(root, L"ShowPaused", media.showPaused);
        InsertBool(root, L"ShowAlbumArt", media.showAlbumArt);
        InsertBool(root, L"ShowDefaultIdleStatus", media.showDefaultIdleStatus);
        InsertBool(root, L"SensitiveKeywordFilter", media.sensitiveKeywordFilter);
        InsertBool(root, L"SuppressBrowserAlbumArt", media.suppressBrowserAlbumArt);
        InsertString(root, L"BlockedAppSiteTerms", media.blockedAppSiteTermsRaw);
        InsertString(root, L"MediaActivityType", ToSettingStringActivityTypeOverride(media.activityTypeOverride));
        root.Insert(kMediaSourcesKey, SerializeMediaSources(media.sources));

        const auto& behavior = settings.behavior;
        InsertBool(root, L"RichPresenceEnabled", behavior.richPresenceEnabled);
        InsertBool(root, L"CloseToTrayOnClose", behavior.closeToTrayOnClose);
        InsertBool(root, L"LaunchOnStartup", behavior.launchOnStartup);
        InsertBool(root, L"StartMinimizedToTray", behavior.startMinimizedToTray);
        InsertBool(root, L"TrayLeftClickToggles", behavior.trayLeftClickToggles);
        InsertString(root, L"ThemeMode", ToSettingString(behavior.themeMode));

        const auto& productive = settings.productive;
        InsertBool(root, L"ProductiveEnabled", productive.enabled);
        InsertString(root, L"ProductiveDetectionMode", ToSettingString(productive.detectionMode));
        InsertBool(root, L"ProductiveShowProjectName", productive.showProjectName);
        InsertString(root, L"ProductiveActivityType", ToSettingStringActivityTypeOverride(productive.activityTypeOverride));
        InsertBool(root, L"ProductiveAppWordEnabled", productive.wordEnabled);
        InsertBool(root, L"ProductiveAppExcelEnabled", productive.excelEnabled);
        InsertBool(root, L"ProductiveAppPowerPointEnabled", productive.powerPointEnabled);
        InsertBool(root, L"ProductiveAppOneNoteEnabled", productive.oneNoteEnabled);
        InsertBool(root, L"ProductiveAppAccessEnabled", productive.accessEnabled);
        InsertBool(root, L"ProductiveAppPublisherEnabled", productive.publisherEnabled);
        InsertBool(root, L"ProductiveAppVisioEnabled", productive.visioEnabled);
        InsertBool(root, L"ProductiveAppProjectEnabled", productive.projectEnabled);
        InsertBool(root, L"ProductiveAppCodexEnabled", productive.codexEnabled);

        const auto& creative = settings.creative;
        InsertBool(root, L"CreativeEnabled", creative.enabled);
        InsertString(root, L"CreativePriority", ToSettingString(creative.priority));
        InsertString(root, L"CreativeDetectionMode", ToSettingString(creative.detectionMode));
        InsertBool(root, L"CreativeShowProjectName", creative.showProjectName);
        InsertBool(root, L"CreativeShowWindowTitle", creative.showWindowTitle);
        InsertString(root, L"CreativeActivityType", ToSettingStringActivityTypeOverride(creative.activityTypeOverride));
        InsertBool(root, L"CreativeAppPhotoshopEnabled", creative.photoshopEnabled);
        InsertBool(root, L"CreativeAppIllustratorEnabled", creative.illustratorEnabled);
        InsertBool(root, L"CreativeAppPremiereEnabled", creative.premiereEnabled);
        InsertBool(root, L"CreativeAppAfterEffectsEnabled", creative.afterEffectsEnabled);
        InsertBool(root, L"CreativeAppInDesignEnabled", creative.inDesignEnabled);
        InsertBool(root, L"CreativeAppAuditionEnabled", creative.auditionEnabled);
        InsertBool(root, L"CreativeAppMediaEncoderEnabled", creative.mediaEncoderEnabled);
        InsertBool(root, L"CreativeAppLightroomEnabled", creative.lightroomEnabled);
        InsertBool(root, L"CreativeAppLightroomClassicEnabled", creative.lightroomClassicEnabled);
        InsertBool(root, L"CreativeAppInCopyEnabled", creative.inCopyEnabled);
        InsertBool(root, L"CreativeAppDreamweaverEnabled", creative.dreamweaverEnabled);
        InsertBool(root, L"CreativeAppAnimateEnabled", creative.animateEnabled);
        InsertBool(root, L"CreativeAppXdEnabled", creative.xdEnabled);
        InsertBool(root, L"CreativeAppBridgeEnabled", creative.bridgeEnabled);
        InsertBool(root, L"CreativeAppCharacterAnimatorEnabled", creative.characterAnimatorEnabled);
        InsertBool(root, L"CreativeAppFrescoEnabled", creative.frescoEnabled);
        InsertBool(root, L"CreativeAppDimensionEnabled", creative.dimensionEnabled);
        InsertBool(root, L"CreativeAppSubstanceEnabled", creative.substanceEnabled);
        InsertBool(root, L"CreativeAppAcrobatEnabled", creative.acrobatEnabled);
        InsertBool(root, L"CreativeAppOtherAdobeEnabled", creative.otherAdobeEnabled);
        InsertString(root, L"CreativePrivacyMode", ToSettingString(creative.privacyMode));
        InsertString(root, L"CreativeIdleBehavior", ToSettingString(creative.idleBehavior));

        return std::wstring(root.Stringify().c_str());
    }

    SettingsJsonParseResult ParseSettingsJson(std::wstring_view json, const PersistedSettings& base)
    {
        SettingsJsonParseResult result{};
        result.settings = base;

        try
        {
            JsonObject root{ nullptr };
            if (!JsonObject::TryParse(winrt::hstring(json), root) || !root)
            {
                result.issues.push_back({ L"Settings", L"The settings document is not valid JSON." });
                return result;
            }

            if (auto version = root.TryLookup(L"schemaVersion"); version && version.ValueType() == JsonValueType::Number)
            {
                const auto number = version.GetNumber();
                if (std::isfinite(number))
                    result.schemaVersion = static_cast<int>(number);
            }

            if (result.schemaVersion > kSettingsSchemaVersion)
            {
                result.issues.push_back({ L"schemaVersion",
                    L"Settings were written by a newer version of the app; unrecognized values were ignored." });
            }

            auto imported = ParseImportedSettings(BuildFlatValueMap(root), base);
            result.settings = std::move(imported.settings);
            result.issues.insert(result.issues.end(), imported.issues.begin(), imported.issues.end());

            if (auto media = root.TryLookup(kMediaSourcesKey); media && media.ValueType() == JsonValueType::Object)
                ParseMediaSources(media.GetObject(), result.settings.media.sources, result.issues);

            result.parsed = true;
        }
        catch (...)
        {
            result.settings = base;
            result.parsed = false;
            result.issues.push_back({ L"Settings", L"The settings document could not be read." });
        }

        return result;
    }
}
