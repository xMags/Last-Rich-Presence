#include "pch.h"
#include "MainWindow.xaml.h"

namespace winrt::Last_Rich_Presence::implementation
{
    // Page controls raise plain callbacks; this is the only place they meet the shell.
    void MainWindow::ConfigurePageControlCallbacks()
    {
        HomePageControlImpl()->SetEnableToggledCallback([this](bool enabled)
        {
            HandleRichPresenceToggled(enabled);
        });

        MusicPageControlImpl()->SetSettingsChangedCallback([this](lrp::ui::MusicPageSettings const& settings)
        {
            HandleMusicSettingsChanged(settings);
        });
        MusicPageControlImpl()->SetForgetSourceCallback([this](std::wstring const& key)
        {
            HandleForgetDiscoveredSource(key);
        });

        ProductivityPageControlImpl()->SetSettingsChangedCallback([this](lrp::ui::ProductivityPageSettings const& settings)
        {
            HandleProductivitySettingsChanged(settings);
        });

        CreativePageControlImpl()->SetSettingsChangedCallback([this](lrp::ui::CreativePageSettings const& settings)
        {
            HandleCreativeSettingsChanged(settings);
        });

        auto* settingsPage = SettingsPageControlImpl();
        settingsPage->SetSettingsChangedCallback([this](lrp::ui::SettingsPageSettings const& settings)
        {
            HandleSettingsPageSettingsChanged(settings);
        });
        settingsPage->SetResetSettingsCallback([this]()
        {
            HandleResetSettings();
        });
        settingsPage->SetExportSettingsCallback([this]()
        {
            m_settings->ExportToFile();
        });
        settingsPage->SetImportSettingsCallback([this]()
        {
            HandleImportSettings();
        });
        settingsPage->SetApplyBlockedTermsCallback([this](winrt::hstring const& blockedTermsRaw)
        {
            HandleApplyBlockedTerms(blockedTermsRaw);
        });
        settingsPage->SetClearDiagnosticsCallback([this]()
        {
            m_diagnosticLog.Clear();
            RefreshDiagnosticsPanel();
            AppendDiagnosticLog(L"INFO", L"diagnostics", L"Log cleared");
        });
        settingsPage->SetExportDiagnosticsCallback([this]()
        {
            HandleExportDiagnostics();
        });
    }
}
