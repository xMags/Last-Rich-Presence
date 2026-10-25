#include "pch.h"
#include "settings/SettingsController.h"

#include "settings/SettingsJsonCodec.h"

#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace
{
    constexpr wchar_t kSettingsExportFileName[] = L"settings-export.json";

    std::wstring UtcTimestamp()
    {
        std::time_t now = std::time(nullptr);
        std::tm utcTime{};
        gmtime_s(&utcTime, &now);

        wchar_t buffer[32]{};
        wcsftime(buffer, 32, L"%Y-%m-%dT%H-%M-%SZ", &utcTime);
        return buffer;
    }
}

namespace lrp::settings
{
    SettingsController::SettingsController(DiagnosticLogger log)
        : m_log(std::move(log))
    {
    }

    void SettingsController::Load()
    {
        auto loadResult = LoadPersistedSettingsWithResult();
        m_settings = std::move(loadResult.settings);
        LogIssues(L"Load settings", loadResult.issues);

        if (loadResult.migratedFromLegacyStore)
        {
            Save();
            m_log(L"INFO", L"settings", L"Moved settings from the previous version's store to settings.json");
        }
    }

    SettingsSaveResult SettingsController::Save()
    {
        auto saveResult = SavePersistedSettingsWithResult(m_settings);
        LogIssues(L"Save settings", saveResult.issues);
        return saveResult;
    }

    void SettingsController::ResetToDefaults()
    {
        m_settings = PersistedSettings{};
    }

    bool SettingsController::ExportToFile()
    {
        try
        {
            const auto directory = GetAppDataDirectory();
            if (directory.empty())
                throw std::runtime_error("no-app-data-directory");

            const auto outputPath = directory / kSettingsExportFileName;
            const auto payloadUtf8 = winrt::to_string(winrt::hstring(SerializeSettingsJson(m_settings, UtcTimestamp())));
            std::ofstream out(outputPath, std::ios::out | std::ios::trunc | std::ios::binary);
            out.write(payloadUtf8.data(), static_cast<std::streamsize>(payloadUtf8.size()));
            out.flush();
            if (!out.good())
                throw std::runtime_error("write-failed");

            m_log(L"INFO", L"settings", L"Exported settings to " + outputPath.wstring());
            return true;
        }
        catch (...)
        {
            m_log(L"ERROR", L"settings", L"Failed to export settings");
            return false;
        }
    }

    bool SettingsController::ImportFromFile()
    {
        try
        {
            const auto directory = GetAppDataDirectory();
            const auto inputPath = directory / kSettingsExportFileName;
            if (directory.empty() || !std::filesystem::exists(inputPath))
            {
                m_log(L"WARN", L"settings", L"No settings-export.json found in " + directory.wstring());
                return false;
            }

            std::ifstream in(inputPath, std::ios::in | std::ios::binary);
            std::string payloadUtf8((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

            auto imported = ParseSettingsJson(std::wstring(winrt::to_hstring(payloadUtf8).c_str()), m_settings);
            LogIssues(L"Import settings", imported.issues);
            if (!imported.parsed)
            {
                m_log(L"WARN", L"settings", L"settings-export.json could not be imported");
                return false;
            }

            m_settings = std::move(imported.settings);
            m_log(
                imported.issues.empty() ? L"INFO" : L"WARN",
                L"settings",
                imported.issues.empty()
                    ? L"Imported settings from " + inputPath.wstring()
                    : L"Imported settings from " + inputPath.wstring() + L" with warnings");
            return true;
        }
        catch (...)
        {
            m_log(L"ERROR", L"settings", L"Failed to import settings");
            return false;
        }
    }

    void SettingsController::LogIssues(const std::wstring& operation, const std::vector<SettingsIssue>& issues) const
    {
        if (issues.empty())
            return;

        std::wstring message;
        for (size_t index = 0; index < issues.size(); ++index)
        {
            if (index > 0)
                message += L"; ";
            message += issues[index].key + L": " + issues[index].message;
        }

        m_log(L"WARN", L"settings", operation + L" warnings: " + message);
    }
}
