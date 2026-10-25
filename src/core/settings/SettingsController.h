#pragma once

#include "AppCallbacks.h"
#include "SettingsModels.h"
#include "SettingsStore.h"

#include <optional>
#include <string>
#include <vector>

namespace lrp::settings
{
    // Owns the in-memory settings and every way they reach disk: the settings file,
    // the user-facing export/import file, and reset to defaults. Problems are written to
    // the diagnostics log rather than thrown.
    //
    // Threading: UI thread only.
    class SettingsController
    {
    public:
        explicit SettingsController(DiagnosticLogger log);

        [[nodiscard]] const PersistedSettings& Current() const noexcept { return m_settings; }
        [[nodiscard]] PersistedSettings& Mutable() noexcept { return m_settings; }

        // Loads settings.json (or migrates the pre-3.0 packaged store, saving once).
        void Load();
        SettingsSaveResult Save();
        void ResetToDefaults();

        // Writes settings-export.json next to settings.json.
        bool ExportToFile();
        // Reads settings-export.json; on success replaces the current settings.
        bool ImportFromFile();

    private:
        void LogIssues(const std::wstring& operation, const std::vector<SettingsIssue>& issues) const;

        DiagnosticLogger m_log;
        PersistedSettings m_settings{};
    };
}
