#include "pch.h"

#include "SettingsStore.h"

#include "SettingsImport.h"
#include "StartupRegistration.h"
#include "settings/SettingsJsonCodec.h"

#include <shlobj.h>

#include <ctime>
#include <fstream>
#include <iterator>
#include <system_error>

namespace
{
    // Same per-user folder the browser native-host manifest already lives under.
    constexpr wchar_t kAppDataFolderName[] = L"LastProjects\\LastRichPresence";
    constexpr wchar_t kSettingsFileName[] = L"settings.json";
    constexpr wchar_t kSettingsTempFileName[] = L"settings.json.tmp";
    constexpr wchar_t kInvalidSettingsFileName[] = L"settings.invalid.json";
    constexpr std::uintmax_t kMaxSettingsFileBytes = 1024 * 1024;

    void AppendIssue(std::vector<lrp::settings::SettingsIssue>& issues, const wchar_t* key, const wchar_t* message)
    {
        issues.push_back({ key, message });
    }

    std::wstring Utf8ToWide(const std::string& utf8)
    {
        if (utf8.empty())
            return {};

        const auto length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
        if (length <= 0)
            return {};

        std::wstring wide(static_cast<size_t>(length), L'\0');
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()), wide.data(), length);
        return wide;
    }

    std::string WideToUtf8(const std::wstring& wide)
    {
        if (wide.empty())
            return {};

        const auto length = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
        if (length <= 0)
            return {};

        std::string utf8(static_cast<size_t>(length), '\0');
        WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), utf8.data(), length, nullptr, nullptr);
        return utf8;
    }

    std::wstring UtcTimestamp()
    {
        std::time_t now = std::time(nullptr);
        std::tm utcTime{};
        gmtime_s(&utcTime, &now);

        wchar_t buffer[32]{};
        wcsftime(buffer, 32, L"%Y-%m-%dT%H:%M:%SZ", &utcTime);
        return buffer;
    }

    // Reads the pre-3.0 settings, which only ever persisted for packaged (MSIX) builds:
    // the WinRT LocalSettings container throws without package identity. The stored keys
    // are the same flat keys the JSON codec understands, so they go through the same parser.
    bool TryReadLegacyLocalSettings(
        const lrp::settings::PersistedSettings& base,
        lrp::settings::PersistedSettings& settingsOut,
        std::vector<lrp::settings::SettingsIssue>& issues)
    {
        if (!lrp::startup::HasPackageIdentity())
            return false;

        try
        {
            auto values = winrt::Windows::Storage::ApplicationData::Current().LocalSettings().Values();
            if (values.Size() == 0)
                return false;

            lrp::settings::ImportedSettingMap imported;
            for (const auto& pair : values)
            {
                const auto key = std::wstring(pair.Key().c_str());
                const auto value = pair.Value();
                if (auto boolValue = value.try_as<winrt::Windows::Foundation::IReference<bool>>())
                    imported[key] = boolValue.Value();
                else if (auto stringValue = value.try_as<winrt::Windows::Foundation::IReference<winrt::hstring>>())
                    imported[key] = std::wstring(stringValue.Value().c_str());
            }

            auto parsed = lrp::settings::ParseImportedSettings(imported, base);
            settingsOut = std::move(parsed.settings);
            issues.insert(issues.end(), parsed.issues.begin(), parsed.issues.end());
            return true;
        }
        catch (...)
        {
            AppendIssue(issues, L"LegacySettings", L"Could not read settings from the previous version's store.");
            return false;
        }
    }

    // Writes to a temp file first and swaps it in, so a crash mid-write can never leave a
    // truncated settings.json behind.
    bool WriteFileAtomically(const std::filesystem::path& target, const std::filesystem::path& temp, const std::string& bytes)
    {
        {
            std::ofstream out(temp, std::ios::out | std::ios::trunc | std::ios::binary);
            if (!out)
                return false;
            out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
            out.flush();
            if (!out.good())
                return false;
        }

        if (!MoveFileExW(temp.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        {
            std::error_code ignored;
            std::filesystem::remove(temp, ignored);
            return false;
        }
        return true;
    }
}

namespace lrp::settings
{
    std::filesystem::path GetAppDataDirectory()
    {
        PWSTR rawPath = nullptr;
        if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_CREATE, nullptr, &rawPath)) || !rawPath)
        {
            CoTaskMemFree(rawPath);
            return {};
        }

        std::filesystem::path directory = std::filesystem::path(rawPath) / kAppDataFolderName;
        CoTaskMemFree(rawPath);

        std::error_code ec;
        std::filesystem::create_directories(directory, ec);
        if (ec)
            return {};

        return directory;
    }

    SettingsLoadResult LoadPersistedSettingsWithResult()
    {
        SettingsLoadResult result{};

        RegistryPreferenceOverrides registryOverrides{};
        registryOverrides.hasLaunchOnStartup = startup::TryReadUserPreferenceBool(
            startup::kLaunchOnStartupRegistryValueName,
            registryOverrides.launchOnStartup);
        registryOverrides.hasStartMinimizedToTray = startup::TryReadUserPreferenceBool(
            startup::kStartMinimizedRegistryValueName,
            registryOverrides.startMinimizedToTray);

        const bool actualRunStartupEnabled = startup::IsRunStartupEnabledForCurrentExecutable();
        const PersistedSettings defaults{};

        const auto directory = GetAppDataDirectory();
        const auto settingsPath = directory.empty() ? std::filesystem::path{} : directory / kSettingsFileName;

        std::error_code ec;
        if (!settingsPath.empty() && std::filesystem::exists(settingsPath, ec))
        {
            const auto size = std::filesystem::file_size(settingsPath, ec);
            bool loaded = false;
            if (!ec && size <= kMaxSettingsFileBytes)
            {
                std::ifstream in(settingsPath, std::ios::in | std::ios::binary);
                std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                auto parsed = ParseSettingsJson(Utf8ToWide(bytes), defaults);
                result.issues.insert(result.issues.end(), parsed.issues.begin(), parsed.issues.end());
                if (parsed.parsed)
                {
                    result.settings = std::move(parsed.settings);
                    loaded = true;
                }
            }

            if (!loaded)
            {
                // Keep the unreadable file for the user instead of overwriting it on the next save.
                const auto invalidPath = directory / kInvalidSettingsFileName;
                std::filesystem::copy_file(settingsPath, invalidPath, std::filesystem::copy_options::overwrite_existing, ec);
                AppendIssue(result.issues, L"Settings",
                    L"settings.json could not be read; using defaults. The unreadable file was kept as settings.invalid.json.");
                result.settings = defaults;
            }
        }
        else if (TryReadLegacyLocalSettings(defaults, result.settings, result.issues))
        {
            result.migratedFromLegacyStore = true;
        }

        SanitizeMediaSourcePreferences(result.settings.media.sources);
        ApplyRegistryPreferenceOverrides(result.settings, registryOverrides, actualRunStartupEnabled);
        return result;
    }

    SettingsSaveResult SavePersistedSettingsWithResult(const PersistedSettings& settings)
    {
        SettingsSaveResult result{};

        const auto directory = GetAppDataDirectory();
        if (directory.empty())
        {
            result.fileSucceeded = false;
            AppendIssue(result.issues, L"Settings", L"Could not open the settings folder; settings were not saved.");
        }
        else
        {
            try
            {
                const auto bytes = WideToUtf8(SerializeSettingsJson(settings, UtcTimestamp()));
                result.fileSucceeded = WriteFileAtomically(directory / kSettingsFileName, directory / kSettingsTempFileName, bytes);
            }
            catch (...)
            {
                result.fileSucceeded = false;
            }

            if (!result.fileSucceeded)
                AppendIssue(result.issues, L"Settings", L"Failed to write settings.json; changes may not persist.");
        }

        // Registry copies let App startup (before settings load) honour start-minimized,
        // and keep launch-on-startup consistent with the Run key.
        auto writeRegistryBool = [&](const wchar_t* key, bool value)
        {
            if (startup::WriteUserPreferenceBool(key, value))
                return;

            result.registrySucceeded = false;
            AppendIssue(result.issues, key, L"Failed to write the registry-backed preference.");
        };

        writeRegistryBool(startup::kLaunchOnStartupRegistryValueName, settings.behavior.launchOnStartup);
        writeRegistryBool(startup::kStartMinimizedRegistryValueName, settings.behavior.startMinimizedToTray);

        if (!startup::DeleteUserPreference(startup::kLegacyShowDefaultIdleStatusRegistryValueName))
        {
            result.registrySucceeded = false;
            AppendIssue(result.issues, startup::kLegacyShowDefaultIdleStatusRegistryValueName,
                L"Failed to remove the obsolete registry-backed preference.");
        }

        return result;
    }
}
