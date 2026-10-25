#pragma once

namespace lrp::startup
{
    inline constexpr wchar_t kAppSettingsRegistryPath[] = L"Software\\LastProjects\\LastRichPresence";
    inline constexpr wchar_t kLaunchOnStartupRegistryValueName[] = L"LaunchOnStartup";
    inline constexpr wchar_t kStartMinimizedRegistryValueName[] = L"StartMinimizedToTray";
    // Written by 3.0.0 and earlier for the removed idle-card setting; deleted on save.
    inline constexpr wchar_t kLegacyShowDefaultIdleStatusRegistryValueName[] = L"ShowDefaultIdleStatus";

    bool HasPackageIdentity();
    bool IsRunStartupEnabledForCurrentExecutable();
    bool SetRunStartupEnabledForCurrentExecutable(bool enabled, bool startMinimizedToTray);
    bool TryReadUserPreferenceBool(const wchar_t* valueName, bool& valueOut);
    bool WriteUserPreferenceBool(const wchar_t* valueName, bool value);
    // True when the value was deleted or did not exist.
    bool DeleteUserPreference(const wchar_t* valueName);
}
