#pragma once

#include "SettingsModels.h"

#include <filesystem>
#include <vector>

namespace lrp::settings
{
    struct SettingsIssue
    {
        std::wstring key;
        std::wstring message;
    };

    struct SettingsLoadResult
    {
        PersistedSettings settings;
        std::vector<SettingsIssue> issues;
        // True when settings came from the pre-3.0 packaged store and should be saved
        // once so the settings file becomes the source of truth.
        bool migratedFromLegacyStore{ false };
    };

    struct SettingsSaveResult
    {
        bool fileSucceeded{ true };
        bool registrySucceeded{ true };
        std::vector<SettingsIssue> issues;
    };

    // %LOCALAPPDATA%\LastProjects\LastRichPresence (shared with the native-host manifest).
    // Holds settings.json plus user-requested exports.
    // Works for unpackaged and packaged builds alike (packaged builds are redirected by
    // Windows into the package's private LocalCache). Empty on failure.
    [[nodiscard]] std::filesystem::path GetAppDataDirectory();

    [[nodiscard]] SettingsLoadResult LoadPersistedSettingsWithResult();
    [[nodiscard]] SettingsSaveResult SavePersistedSettingsWithResult(const PersistedSettings& settings);
}
