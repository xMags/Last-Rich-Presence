#pragma once

#include "MainWindow.g.h"
#include "AppPage.h"
#include "DiagnosticsLog.h"
#include "PageModels.h"
#include "WindowTrayController.h"
#include "HomePageControl.xaml.h"
#include "MusicPageControl.xaml.h"
#include "ProductivityPageControl.xaml.h"
#include "CreativePageControl.xaml.h"
#include "SettingsPageControl.xaml.h"
#include "ActivityIconLoader.h"
#include "ConnectionInfoBarPresenter.h"
#include "MediaThumbnailLoader.h"
#include "ShellNavigator.h"
#include "lanes/CreativeLaneController.h"
#include "lanes/ProductiveLaneController.h"
#include "media/MediaLane.h"
#include "settings/LaunchOnStartupCoordinator.h"
#include "settings/SettingsController.h"

#include <atomic>
#include <memory>
#include <string>
#include <utility>

namespace winrt::Last_Rich_Presence::implementation
{
    // Application shell: window chrome, tray, theme, page hosting, and the wiring between
    // pages and the three activity lanes. The lanes, settings, and presenters own the
    // actual behaviour; this class only routes events between them.
    struct MainWindow : MainWindowT<MainWindow>
    {
        MainWindow() = default;
        ~MainWindow();

        void InitWindow();
        void HandleRedirectedActivation();

        void OnNavSelectionChanged(winrt::Microsoft::UI::Xaml::Controls::NavigationView const& sender,
                                   winrt::Microsoft::UI::Xaml::Controls::NavigationViewSelectionChangedEventArgs const& args);

    private:
        // --- startup / shutdown ---
        void CreateRuntime();
        void InitializeWindowChromeAndTray();
        void InitializeSystemTray();
        void ConfigurePageControlCallbacks();
        void StartRuntime();
        void ShutdownWindow();

        // --- settings ---
        void ApplySettingsToApp();
        void ApplyRuntimeStateForSettings();
        void ApplyLaunchOnStartup(bool userInitiated);
        void OnLaunchOnStartupResolved(const lrp::settings::LaunchOnStartupCoordinator::Result& result);
        void ApplyThemeMode();
        void SaveSettings();

        // --- page events ---
        void HandleRichPresenceToggled(bool enabled);
        void HandleMusicSettingsChanged(lrp::ui::MusicPageSettings const& settings);
        void HandleForgetDiscoveredSource(std::wstring const& key);
        void HandleDiscoveredSourcesChanged(const lrp::media::MediaSourcePreferences& preferences);
        void HandleProductivitySettingsChanged(lrp::ui::ProductivityPageSettings const& settings);
        void HandleCreativeSettingsChanged(lrp::ui::CreativePageSettings const& settings);
        void HandleSettingsPageSettingsChanged(lrp::ui::SettingsPageSettings const& settings);
        void HandleApplyBlockedTerms(winrt::hstring const& blockedTermsRaw);
        void HandleResetSettings();
        void HandleImportSettings();
        void HandleExportDiagnostics();
        void HandleTrayMenuCommand(lrp::ui::TrayMenuCommand command);

        // --- view refresh ---
        void OnMediaChanged(const MediaInfo& media);
        void RefreshMediaViews();
        void RefreshProductiveViews();
        void RefreshCreativeViews();
        void RefreshHome();
        void RefreshConnectionStatus();
        void OnProgressTick();
        void SetWaveAnimationsActive(bool active);
        [[nodiscard]] bool IsMotionEnabled() const;
        // Position and duration to display for the current media, in seconds.
        [[nodiscard]] std::pair<int, int> CurrentMediaTimeline() const;

        // --- diagnostics ---
        void AppendDiagnosticLog(const std::wstring& level, const std::wstring& component, const std::wstring& message);
        void RefreshDiagnosticsPanel();

        implementation::HomePageControl* HomePageControlImpl();
        implementation::MusicPageControl* MusicPageControlImpl();
        implementation::ProductivityPageControl* ProductivityPageControlImpl();
        implementation::CreativePageControl* CreativePageControlImpl();
        implementation::SettingsPageControl* SettingsPageControlImpl();

        // Cleared at shutdown; tasks posted to the UI thread check it before running.
        std::shared_ptr<std::atomic<bool>> m_alive{ std::make_shared<std::atomic<bool>>(true) };
        Microsoft::UI::Dispatching::DispatcherQueue m_dispatcherQueue{ nullptr };

        lrp::DiagnosticsLog m_diagnosticLog;
        std::unique_ptr<lrp::settings::SettingsController> m_settings;
        std::shared_ptr<lrp::settings::LaunchOnStartupCoordinator> m_launchOnStartup;
        std::unique_ptr<lrp::media::MediaLane> m_mediaLane;
        std::unique_ptr<lrp::lanes::ProductiveLaneController> m_productiveLane;
        std::unique_ptr<lrp::lanes::CreativeLaneController> m_creativeLane;

        std::shared_ptr<lrp::ui::ShellNavigator> m_navigator;
        std::shared_ptr<lrp::ui::ConnectionInfoBarPresenter> m_connectionBanner;
        std::shared_ptr<lrp::ui::MediaThumbnailLoader> m_thumbnailLoader;
        std::shared_ptr<lrp::ui::ActivityIconLoader> m_productiveIconLoader;
        std::shared_ptr<lrp::ui::ActivityIconLoader> m_creativeIconLoader;
        lrp::ui::WindowTrayController m_trayController;
        Microsoft::UI::Xaml::DispatcherTimer m_progressTimer{ nullptr };

        std::wstring m_lastUiTrackKey;
        std::wstring m_lastUiSourceKey;
        bool m_windowInitialized{ false };
        bool m_isShuttingDown{ false };
        bool m_exitRequested{ false };
        bool m_reduceMotionRequested{ false };
    };
}

namespace winrt::Last_Rich_Presence::factory_implementation
{
    struct MainWindow : MainWindowT<MainWindow, implementation::MainWindow>
    {
    };
}
