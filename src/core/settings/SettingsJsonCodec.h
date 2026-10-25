#pragma once

#include "SettingsImport.h"
#include "SettingsModels.h"

#include <string>
#include <string_view>
#include <vector>

namespace lrp::settings
{
    // Version 3 adds the media source allowlist ("MediaSources") and drops
    // "StrictBrowserPrivacy". Older documents still load; unknown keys are ignored.
    inline constexpr int kSettingsSchemaVersion = 3;

    // One JSON document format serves both the on-disk settings file and the
    // user-facing export, so an export can be dropped in as a settings file.
    [[nodiscard]] std::wstring SerializeSettingsJson(const PersistedSettings& settings, std::wstring_view generatedAtUtc);

    struct SettingsJsonParseResult
    {
        bool parsed{ false };
        int schemaVersion{ 0 };
        PersistedSettings settings;
        std::vector<SettingsIssue> issues;
    };

    // Applies every recognized value from `json` on top of `base`. Invalid values are
    // reported as issues and leave the base value in place. Never throws.
    [[nodiscard]] SettingsJsonParseResult ParseSettingsJson(std::wstring_view json, const PersistedSettings& base);
}
