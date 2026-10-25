#include "pch.h"
#include "MainWindow.xaml.h"

#include "AppLogoResolver.h"
#include "BrowserNativeMessaging.h"
#include "DiagnosticsReport.h"
#include "PageStateBuilders.h"
#include "SettingsUiBinder.h"
#include "TextUtilities.h"
#include "WindowChrome.h"
#if __has_include("MainWindow.g.cpp")
#include "MainWindow.g.cpp"
#endif

#include <winrt/Windows.UI.ViewManagement.h>

#include <microsoft.ui.xaml.window.h>
#include <shellapi.h>

#include <ctime>
#include <filesystem>
#include <fstream>

#pragma comment(lib, "shell32.lib")

namespace
{
    using winrt::Microsoft::UI::Xaml::FrameworkElement;
    using winrt::Microsoft::UI::Xaml::Controls::NavigationView;
    using winrt::Microsoft::UI::Xaml::Controls::NavigationViewSelectionChangedEventArgs;

    constexpr int32_t kDefaultWindowWidth = 1230;
    constexpr int32_t kDefaultWindowHeight = 845;

    bool IsStartMinimizedLaunchRequested()
    {
        int argCount = 0;
        auto args = CommandLineToArgvW(GetCommandLineW(), &argCount);
        if (!args)
            return false;

        bool requested = false;
        for (int index = 1; index < argCount; ++index)
        {
            auto arg = lrp::ToLowerCopy(lrp::TrimCopy(args[index]));
            if (arg == L"--start-minimized" || arg == L"/start-minimized")
            {
                requested = true;
                break;
            }
        }

        LocalFree(args);
        return requested;
    }

    std::filesystem::path GetExecutableDirectory()
    {
        wchar_t modulePath[MAX_PATH]{};
        GetModuleFileNameW(nullptr, modulePath, MAX_PATH);
        return std::filesystem::path(modulePath).parent_path();
    }

    std::wstring BuildUtcTimestampString()
    {
        std::time_t now = std::time(nullptr);
        std::tm utcTime{};
        gmtime_s(&utcTime, &now);

        wchar_t buffer[32]{};
        wcsftime(buffer, 32, L"%Y-%m-%dT%H-%M-%SZ", &utcTime);
        return buffer;
    }
}

namespace winrt::Last_Rich_Presence::implementation
{
    MainWindow::~MainWindow()
    {
        ShutdownWindow();
    }

    HomePageControl* MainWindow::HomePageControlImpl()
    {
        return winrt::get_self<implementation::HomePageControl>(HomePage());
    }

    MusicPageControl* MainWindow::MusicPageControlImpl()
    {
        return winrt::get_self<implementation::MusicPageControl>(MusicPage());
    }

    ProductivityPageControl* MainWindow::ProductivityPageControlImpl()
    {
        return winrt::get_self<implementation::ProductivityPageControl>(ProductivityPage());
    }

    CreativePageControl* MainWindow::CreativePageControlImpl()
    {
        return winrt::get_self<implementation::CreativePageControl>(CreativePage());
    }

    SettingsPageControl* MainWindow::SettingsPageControlImpl()
    {
        return winrt::get_self<implementation::SettingsPageControl>(SettingsPage());
    }

    // =====================================================================
    // Startup
    // =====================================================================

    void MainWindow::InitWindow()
    {
        InitializeComponent();
        m_windowInitialized = true;
        m_dispatcherQueue = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        RefreshDiagnosticsPanel();

        try
        {
            m_reduceMotionRequested = !Windows::UI::ViewManagement::UISettings().AnimationsEnabled();
        }
        catch (...)
        {
            m_reduceMotionRequested = false;
        }

        CreateRuntime();
        ConfigurePageControlCallbacks();
        m_navigator->Initialize();
        RefreshProductiveViews();
        RefreshCreativeViews();
        AppendDiagnosticLog(L"INFO", L"app", L"Main window initialized");

        InitializeWindowChromeAndTray();

        m_settings->Load();
        ApplySettingsToApp();
        RefreshProductiveViews();
        RefreshCreativeViews();
        RefreshMediaViews();
        ApplyLaunchOnStartup(false);

        const auto& behavior = m_settings->Current().behavior;
        if ((behavior.startMinimizedToTray || IsStartMinimizedLaunchRequested()) && !m_isShuttingDown)
        {
            if (m_trayController.IsReady())
            {
                m_trayController.HideToTray();
            }
            else
            {
                Activate();
                AppendDiagnosticLog(
                    L"WARN",
                    L"tray",
                    L"Start hidden requested, but tray initialization failed. Showing the main window instead.");
            }
        }

        StartRuntime();
    }

    void MainWindow::CreateRuntime()
    {
        // Work posted from detector and pipe threads runs on this window's UI thread, and
        // only while the window is alive.
        lrp::UiPoster post = [alive = m_alive, dispatcher = m_dispatcherQueue](lrp::UiTask task)
        {
            if (!dispatcher || !alive->load())
                return;
            dispatcher.TryEnqueue([alive, task = std::move(task)]()
            {
                if (alive->load())
                    task();
            });
        };
        lrp::DiagnosticLogger log = [this](const std::wstring& level, const std::wstring& component, const std::wstring& message)
        {
            AppendDiagnosticLog(level, component, message);
        };

        m_settings = std::make_unique<lrp::settings::SettingsController>(log);
        m_launchOnStartup = std::make_shared<lrp::settings::LaunchOnStartupCoordinator>(log);
        m_launchOnStartup->SetResultCallback([this](const lrp::settings::LaunchOnStartupCoordinator::Result& result)
        {
            OnLaunchOnStartupResolved(result);
        });

        m_mediaLane = std::make_unique<lrp::media::MediaLane>(post, log);
        m_mediaLane->SetMediaChangedCallback([this](const MediaInfo& media)
        {
            OnMediaChanged(media);
        });
        m_mediaLane->SetPreferencesChangedCallback([this](const lrp::media::MediaSourcePreferences& preferences)
        {
            HandleDiscoveredSourcesChanged(preferences);
        });

        m_productiveLane = std::make_unique<lrp::lanes::ProductiveLaneController>(post, log);
        m_productiveLane->SetActivityChangedCallback([this]()
        {
            RefreshProductiveViews();
        });

        m_creativeLane = std::make_unique<lrp::lanes::CreativeLaneController>(post, log);
        m_creativeLane->SetActivityChangedCallback([this]()
        {
            RefreshCreativeViews();
        });
        m_creativeLane->SetMediaPlayingProvider([this]()
        {
            const auto& media = m_mediaLane->LastMedia();
            return !media.title.empty() && media.isPlaying;
        });

        auto isMotionEnabled = [this]() { return IsMotionEnabled(); };

        std::vector<lrp::ui::ShellPageRoute> routes{
            { lrp::ui::AppPage::Home, HomePage(), HomeNavItem(), [this]() { HomePageControlImpl()->ResetScrollPosition(); } },
            { lrp::ui::AppPage::Music, MusicPage(), MusicNavItem(), [this]() { MusicPageControlImpl()->ResetScrollPosition(); } },
            { lrp::ui::AppPage::Creative, CreativePage(), CreativeNavItem(), [this]() { CreativePageControlImpl()->ResetScrollPosition(); } },
            { lrp::ui::AppPage::Productivity, ProductivityPage(), ProductivityNavItem(), [this]() { ProductivityPageControlImpl()->ResetScrollPosition(); } },
            { lrp::ui::AppPage::Settings, SettingsPage(), SettingsNavItem(), [this]() { SettingsPageControlImpl()->ResetScrollPosition(); } },
        };
        m_navigator = std::make_shared<lrp::ui::ShellNavigator>(NavView(), std::move(routes), isMotionEnabled, log);
        m_connectionBanner = std::make_shared<lrp::ui::ConnectionInfoBarPresenter>(ConnectionInfoBar(), isMotionEnabled, log);

        // The loaders hold the page controls, not the window, so a late callback can never
        // reach a destroyed MainWindow.
        auto home = HomePage();
        auto music = MusicPage();
        auto productivity = ProductivityPage();
        auto creative = CreativePage();
        m_thumbnailLoader = std::make_shared<lrp::ui::MediaThumbnailLoader>(
            [music, home](Microsoft::UI::Xaml::Media::ImageSource const& image)
            {
                winrt::get_self<implementation::MusicPageControl>(music)->SetAlbumThumbnail(image);
                winrt::get_self<implementation::HomePageControl>(home)->SetMiniThumbnail(image);
            },
            [music, home]()
            {
                winrt::get_self<implementation::MusicPageControl>(music)->ClearAlbumThumbnail();
                winrt::get_self<implementation::HomePageControl>(home)->ClearMiniThumbnail();
            });
        m_productiveIconLoader = std::make_shared<lrp::ui::ActivityIconLoader>(
            [productivity, home](Microsoft::UI::Xaml::Media::ImageSource const& image)
            {
                winrt::get_self<implementation::ProductivityPageControl>(productivity)->SetDetectedAppIcon(image);
                winrt::get_self<implementation::HomePageControl>(home)->SetProductiveAppIcon(image);
            },
            [productivity, home]()
            {
                winrt::get_self<implementation::ProductivityPageControl>(productivity)->ClearDetectedAppIcon();
                winrt::get_self<implementation::HomePageControl>(home)->ClearProductiveAppIcon();
            });
        m_creativeIconLoader = std::make_shared<lrp::ui::ActivityIconLoader>(
            [creative, home](Microsoft::UI::Xaml::Media::ImageSource const& image)
            {
                winrt::get_self<implementation::CreativePageControl>(creative)->SetDetectedAppIcon(image);
                winrt::get_self<implementation::HomePageControl>(home)->SetCreativeAppIcon(image);
            },
            [creative, home]()
            {
                winrt::get_self<implementation::CreativePageControl>(creative)->ClearDetectedAppIcon();
                winrt::get_self<implementation::HomePageControl>(home)->ClearCreativeAppIcon();
            });
    }

    void MainWindow::InitializeWindowChromeAndTray()
    {
        lrp::ui::ConfigureFixedSizeWindow(
            this->AppWindow(),
            kDefaultWindowWidth,
            kDefaultWindowHeight,
            GetExecutableDirectory() / L"Assets" / L"logo.ico");

        SetTitleBar(AppTitleBar());
        ApplyThemeMode();
        InitializeSystemTray();
        Closed([this](auto const&, auto const&)
        {
            ShutdownWindow();
        });
    }

    void MainWindow::InitializeSystemTray()
    {
        auto windowNative = this->try_as<IWindowNative>();
        if (!windowNative)
            return;

        HWND hwnd{};
        if (FAILED(windowNative->get_WindowHandle(&hwnd)) || !hwnd)
            return;

        m_trayController.SetBeforeShowCallback([this]()
        {
            Activate();
        });
        m_trayController.SetLogCallback([this](std::wstring const& level, std::wstring const& component, std::wstring const& message)
        {
            AppendDiagnosticLog(level, component, message);
        });
        m_trayController.SetMenuCommandCallback([this](lrp::ui::TrayMenuCommand command)
        {
            HandleTrayMenuCommand(command);
        });
        m_trayController.SetShouldInterceptCloseCallback([this]()
        {
            return !m_isShuttingDown && !m_exitRequested;
        });
        m_trayController.SetVisibilityChangedCallback([this](bool visible)
        {
            if (visible)
            {
                const auto& media = m_mediaLane->LastMedia();
                SetWaveAnimationsActive(!media.title.empty() && media.isPlaying);
                RefreshConnectionStatus();
                return;
            }

            // Nothing animates while hidden in the tray.
            SetWaveAnimationsActive(false);
            HomePageControlImpl()->SetLivePulseActive(false, IsMotionEnabled());
            HomePageControlImpl()->HideTrackTransitionSkeleton();
        });

        const auto& behavior = m_settings->Current().behavior;
        m_trayController.SetCloseToTrayOnClose(behavior.closeToTrayOnClose);
        m_trayController.SetTrayLeftClickToggles(behavior.trayLeftClickToggles);
        m_trayController.SetPresenceEnabled(behavior.richPresenceEnabled);
        if (!m_trayController.Initialize(hwnd, GetExecutableDirectory() / L"Assets" / L"logo.ico"))
            AppendDiagnosticLog(L"WARN", L"tray", L"Tray controller failed to initialize");
    }

    void MainWindow::StartRuntime()
    {
        const bool enabled = m_settings->Current().behavior.richPresenceEnabled;
        m_mediaLane->Start(enabled);
        m_productiveLane->Start();
        m_creativeLane->Start();

        m_progressTimer = Microsoft::UI::Xaml::DispatcherTimer();
        m_progressTimer.Interval(std::chrono::seconds(1));
        m_progressTimer.Tick([this](auto const&, auto const&)
        {
            OnProgressTick();
        });
        m_progressTimer.Start();

        RefreshConnectionStatus();
    }

    void MainWindow::HandleRedirectedActivation()
    {
        AppendDiagnosticLog(L"INFO", L"app", L"Received redirected activation");
        m_trayController.ShowFromTray();
        Activate();
    }

    void MainWindow::OnNavSelectionChanged(NavigationView const&, NavigationViewSelectionChangedEventArgs const& args)
    {
        if (m_windowInitialized && m_navigator)
            m_navigator->OnSelectionChanged(args);
    }

    // =====================================================================
    // Shutdown
    // =====================================================================

    void MainWindow::ShutdownWindow()
    {
        if (m_isShuttingDown)
            return;
        m_isShuttingDown = true;
        m_exitRequested = true;

        if (!m_windowInitialized)
        {
            m_alive->store(false);
            return;
        }

        AppendDiagnosticLog(L"INFO", L"app", L"Shutting down");
        m_alive->store(false);

        if (m_progressTimer)
        {
            m_progressTimer.Stop();
            m_progressTimer = nullptr;
        }

        if (m_thumbnailLoader) m_thumbnailLoader->Shutdown();
        if (m_productiveIconLoader) m_productiveIconLoader->Shutdown();
        if (m_creativeIconLoader) m_creativeIconLoader->Shutdown();
        if (m_connectionBanner) m_connectionBanner->Shutdown();
        if (m_navigator) m_navigator->Shutdown();

        // Each lane clears its Discord activity and stops its detector.
        if (m_productiveLane) m_productiveLane->Shutdown();
        if (m_creativeLane) m_creativeLane->Shutdown();
        m_trayController.Shutdown();
        if (m_mediaLane) m_mediaLane->Shutdown();
    }

    // =====================================================================
    // Settings
    // =====================================================================

    void MainWindow::ApplySettingsToApp()
    {
        const auto& settings = m_settings->Current();
        const bool enabled = settings.behavior.richPresenceEnabled;

        m_trayController.SetCloseToTrayOnClose(settings.behavior.closeToTrayOnClose);
        m_trayController.SetTrayLeftClickToggles(settings.behavior.trayLeftClickToggles);
        m_trayController.SetPresenceEnabled(enabled);

        m_mediaLane->ApplySettings(settings.media);
        m_productiveLane->ApplySettings(settings.productive);
        m_productiveLane->SetGlobalEnabled(enabled);
        m_creativeLane->ApplySettings(settings.creative);
        m_creativeLane->SetGlobalEnabled(enabled);

        MusicPageControlImpl()->ApplySettings(lrp::ui::BuildMusicPageSettings(settings));
        SettingsPageControlImpl()->ApplySettings(lrp::ui::BuildSettingsPageSettings(settings));
        ProductivityPageControlImpl()->ApplySettings(lrp::ui::BuildProductivityPageSettings(settings));
        CreativePageControlImpl()->ApplySettings(lrp::ui::BuildCreativePageSettings(settings));

        ApplyThemeMode();
    }

    // After settings were replaced wholesale (reset, import): bring every lane in line.
    void MainWindow::ApplyRuntimeStateForSettings()
    {
        m_productiveLane->ApplyRuntimeState();
        m_creativeLane->ApplyRuntimeState();
        m_mediaLane->SetRichPresenceEnabled(m_settings->Current().behavior.richPresenceEnabled);
        m_mediaLane->Reevaluate();

        RefreshProductiveViews();
        RefreshCreativeViews();
        RefreshMediaViews();
        RefreshConnectionStatus();
    }

    void MainWindow::ApplyLaunchOnStartup(bool userInitiated)
    {
        const auto& behavior = m_settings->Current().behavior;
        m_launchOnStartup->Apply(behavior.launchOnStartup, behavior.startMinimizedToTray, userInitiated, true);
    }

    void MainWindow::OnLaunchOnStartupResolved(const lrp::settings::LaunchOnStartupCoordinator::Result& result)
    {
        if (m_isShuttingDown)
            return;

        auto& behavior = m_settings->Mutable().behavior;
        const bool changed = behavior.launchOnStartup != result.applied;
        behavior.launchOnStartup = result.applied;
        SettingsPageControlImpl()->ApplySettings(lrp::ui::BuildSettingsPageSettings(m_settings->Current()));

        if (result.persist && changed)
            SaveSettings();
    }

    void MainWindow::ApplyThemeMode()
    {
        const auto themeMode = m_settings ? m_settings->Current().behavior.themeMode : AppThemeMode::FollowSystem;
        lrp::ui::ApplyWindowTheme(this->AppWindow(), Content().try_as<FrameworkElement>(), themeMode);
    }

    void MainWindow::SaveSettings()
    {
        m_settings->Save();
    }

    // =====================================================================
    // Page events
    // =====================================================================

    void MainWindow::HandleRichPresenceToggled(bool enabled)
    {
        auto& behavior = m_settings->Mutable().behavior;
        if (behavior.richPresenceEnabled == enabled)
            return;

        behavior.richPresenceEnabled = enabled;
        m_trayController.SetPresenceEnabled(enabled);
        m_productiveLane->SetGlobalEnabled(enabled);
        m_creativeLane->SetGlobalEnabled(enabled);
        m_productiveLane->ApplyRuntimeState();
        m_creativeLane->ApplyRuntimeState();
        m_mediaLane->SetRichPresenceEnabled(enabled);

        RefreshProductiveViews();
        RefreshCreativeViews();
        SaveSettings();
        RefreshConnectionStatus();
    }

    void MainWindow::HandleMusicSettingsChanged(lrp::ui::MusicPageSettings const& settings)
    {
        if (settings == lrp::ui::BuildMusicPageSettings(m_settings->Current()))
            return;

        lrp::ui::ApplyMusicPageSettings(m_settings->Mutable(), settings);
        m_mediaLane->ApplySettings(m_settings->Current().media);
        RefreshMediaViews();
        m_mediaLane->RefreshPresence();
        SaveSettings();
        m_mediaLane->Reevaluate();
    }

    void MainWindow::HandleForgetDiscoveredSource(std::wstring const& key)
    {
        if (!lrp::media::ForgetDiscoveredSource(m_settings->Mutable().media.sources, key))
            return;

        m_mediaLane->ApplySettings(m_settings->Current().media);
        MusicPageControlImpl()->ApplySettings(lrp::ui::BuildMusicPageSettings(m_settings->Current()));
        SaveSettings();
        AppendDiagnosticLog(L"INFO", L"media", L"Forgot discovered app " + key);
        m_mediaLane->Reevaluate();
    }

    void MainWindow::HandleDiscoveredSourcesChanged(const lrp::media::MediaSourcePreferences& preferences)
    {
        // Only additions arrive here; the user's own toggles go through the Music page.
        auto& sources = m_settings->Mutable().media.sources;
        for (const auto& source : preferences.discovered)
        {
            if (!lrp::media::FindDiscoveredSource(sources, source.key))
                AppendDiagnosticLog(L"INFO", L"media", L"Discovered media app " + source.displayName + L" (" + source.appUserModelId + L"); hidden until enabled");
        }

        sources = preferences;
        MusicPageControlImpl()->ApplySettings(lrp::ui::BuildMusicPageSettings(m_settings->Current()));
        SaveSettings();
    }

    void MainWindow::HandleProductivitySettingsChanged(lrp::ui::ProductivityPageSettings const& settings)
    {
        if (settings == lrp::ui::BuildProductivityPageSettings(m_settings->Current()))
            return;

        lrp::ui::ApplyProductivityPageSettings(m_settings->Mutable(), settings);
        m_productiveLane->ApplySettings(m_settings->Current().productive);
        m_productiveLane->ApplyRuntimeState();
        RefreshProductiveViews();
        SaveSettings();
    }

    void MainWindow::HandleCreativeSettingsChanged(lrp::ui::CreativePageSettings const& settings)
    {
        if (settings == lrp::ui::BuildCreativePageSettings(m_settings->Current()))
            return;

        lrp::ui::ApplyCreativePageSettings(m_settings->Mutable(), settings);
        m_creativeLane->ApplySettings(m_settings->Current().creative);
        m_creativeLane->ApplyRuntimeState();
        RefreshCreativeViews();
        SaveSettings();
    }

    void MainWindow::HandleSettingsPageSettingsChanged(lrp::ui::SettingsPageSettings const& settings)
    {
        auto currentSettings = lrp::ui::BuildSettingsPageSettings(m_settings->Current());
        // Blocked terms only change through the explicit Apply button.
        currentSettings.blockedAppSitesRaw = settings.blockedAppSitesRaw;
        if (settings == currentSettings)
            return;

        const bool launchOnStartupChanged = currentSettings.launchOnStartup != settings.launchOnStartup;
        const bool startupLaunchModeChanged =
            currentSettings.startMinimizedToTray != settings.startMinimizedToTray && settings.launchOnStartup;

        lrp::ui::ApplySettingsPageSettings(m_settings->Mutable(), settings, false);
        const auto& current = m_settings->Current();

        m_trayController.SetCloseToTrayOnClose(current.behavior.closeToTrayOnClose);
        m_trayController.SetTrayLeftClickToggles(current.behavior.trayLeftClickToggles);
        m_mediaLane->ApplySettings(current.media);
        m_productiveLane->ApplySettings(current.productive);
        m_creativeLane->ApplySettings(current.creative);
        ApplyThemeMode();

        m_mediaLane->RefreshPresence();
        m_productiveLane->Sync();
        m_creativeLane->Sync();
        RefreshCreativeViews();
        m_mediaLane->Reevaluate();

        // Save first so the requested startup state reaches disk even if the system later
        // refuses it; the resolution callback saves again when the outcome differs.
        SaveSettings();
        if (launchOnStartupChanged)
            ApplyLaunchOnStartup(true);
        else if (startupLaunchModeChanged)
            ApplyLaunchOnStartup(false);
    }

    void MainWindow::HandleApplyBlockedTerms(winrt::hstring const& blockedTermsRaw)
    {
        auto& media = m_settings->Mutable().media;
        const auto blockedTerms = std::wstring(blockedTermsRaw);
        if (media.blockedAppSiteTermsRaw != blockedTerms)
        {
            media.blockedAppSiteTermsRaw = blockedTerms;
            m_mediaLane->ApplySettings(media);
            SaveSettings();
            m_mediaLane->Reevaluate();
        }

        SettingsPageControlImpl()->ApplySettings(lrp::ui::BuildSettingsPageSettings(m_settings->Current()));
    }

    void MainWindow::HandleResetSettings()
    {
        m_settings->ResetToDefaults();
        ApplySettingsToApp();
        ApplyLaunchOnStartup(false);
        ApplyRuntimeStateForSettings();
        SaveSettings();
        AppendDiagnosticLog(L"INFO", L"settings", L"Reset settings to defaults");
    }

    void MainWindow::HandleImportSettings()
    {
        if (!m_settings->ImportFromFile())
            return;

        ApplySettingsToApp();
        ApplyLaunchOnStartup(false);
        ApplyRuntimeStateForSettings();
        SaveSettings();
    }

    void MainWindow::HandleExportDiagnostics()
    {
        try
        {
            const lrp::DiagnosticsReportInput input{
                .generatedAtUtc = BuildUtcTimestampString(),
                .mergeState = m_mediaLane->MergeState(),
                .lastMedia = m_mediaLane->LastMedia(),
                .decision = m_mediaLane->LastDecision(),
                .sessionCount = m_mediaLane->SessionCount(),
                .bridge = m_mediaLane->BridgeStatus(),
                .hints = m_mediaLane->Hints(),
                .mediaDiscord = m_mediaLane->TransportStatus(),
                .productiveDiscord = m_productiveLane->TransportStatus(),
                .creativeDiscord = m_creativeLane->TransportStatus(),
                .productiveLane = m_productiveLane->LaneState(),
                .creativeLane = m_creativeLane->LaneState(),
                .logLines = m_diagnosticLog.Lines(),
            };
            const auto payload = lrp::BuildDiagnosticsReportJson(input);

            const auto basePath = lrp::settings::GetAppDataDirectory();
            if (basePath.empty())
                throw std::runtime_error("no-app-data-directory");
            const auto outputPath = basePath / (L"diagnostics-" + BuildUtcTimestampString() + L".json");

            const auto payloadUtf8 = winrt::to_string(winrt::hstring(payload));
            std::ofstream out(outputPath, std::ios::out | std::ios::trunc | std::ios::binary);
            out.write(payloadUtf8.data(), static_cast<std::streamsize>(payloadUtf8.size()));
            out.flush();
            if (!out.good())
                throw std::runtime_error("write-failed");

            AppendDiagnosticLog(L"INFO", L"diagnostics", L"Exported JSON to " + outputPath.wstring());
        }
        catch (...)
        {
            AppendDiagnosticLog(L"ERROR", L"diagnostics", L"Failed to export JSON snapshot");
        }
    }

    void MainWindow::HandleTrayMenuCommand(lrp::ui::TrayMenuCommand command)
    {
        switch (command)
        {
        case lrp::ui::TrayMenuCommand::TogglePresence:
            HandleRichPresenceToggled(!m_settings->Current().behavior.richPresenceEnabled);
            break;
        case lrp::ui::TrayMenuCommand::Exit:
            m_exitRequested = true;
            AppendDiagnosticLog(L"INFO", L"tray", L"Exit requested from system tray");
            m_trayController.Shutdown();
            Close();
            break;
        default:
            break;
        }
    }

    // =====================================================================
    // View refresh
    // =====================================================================

    void MainWindow::OnMediaChanged(const MediaInfo& media)
    {
        const bool hasMedia = !media.title.empty();
        auto trackKey = lrp::NormalizeForMatch(media.title + L" " + media.artist);
        auto sourceKey = lrp::NormalizeForMatch(media.sourceDisplayName + L" " + media.sourceName);
        const bool animateTrack = hasMedia && !trackKey.empty() && trackKey != m_lastUiTrackKey;
        const bool animateSource = hasMedia && !sourceKey.empty() && sourceKey != m_lastUiSourceKey;

        RefreshConnectionStatus();
        RefreshMediaViews();
        m_thumbnailLoader->Update(media.thumbnail);

        auto* home = HomePageControlImpl();
        if (!hasMedia)
        {
            home->HideTrackTransitionSkeleton();
            m_lastUiTrackKey.clear();
            m_lastUiSourceKey.clear();
            return;
        }

        m_lastUiTrackKey = std::move(trackKey);
        m_lastUiSourceKey = std::move(sourceKey);

        const bool motionEnabled = IsMotionEnabled();
        if (animateSource && motionEnabled)
            home->PulseSourceCard();
        if (animateTrack)
        {
            if (motionEnabled)
            {
                home->PulseMiniPlayer();
                home->ShowTrackTransitionSkeleton(motionEnabled);
            }
            else
            {
                home->HideTrackTransitionSkeleton();
            }
        }
    }

    std::pair<int, int> MainWindow::CurrentMediaTimeline() const
    {
        const auto& media = m_mediaLane->LastMedia();
        if (media.title.empty())
            return { 0, 0 };

        int position = 0;
        int duration = 0;
        if (m_mediaLane->TryGetLiveTimeline(media, position, duration))
            return { position, duration };

        duration = static_cast<int>(media.duration.count());
        position = static_cast<int>(media.position.count());
        if (media.isPlaying && media.startTime.time_since_epoch().count() > 0)
        {
            position = static_cast<int>(std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now() - media.startTime).count());
        }

        if (position < 0)
            position = 0;
        if (duration > 0 && position > duration)
            position = duration;
        return { position, duration };
    }

    void MainWindow::RefreshMediaViews()
    {
        const auto& media = m_mediaLane->LastMedia();
        const auto [position, duration] = CurrentMediaTimeline();
        const bool motionEnabled = IsMotionEnabled();

        const auto musicState = lrp::ui::BuildMusicPageState({
            .media = media,
            .positionSeconds = position,
            .durationSeconds = duration,
            .motionEnabled = motionEnabled,
            .richPresenceEnabled = m_settings->Current().behavior.richPresenceEnabled,
            .settings = m_settings->Current().media,
            .decision = m_mediaLane->LastDecision(),
        });
        MusicPageControlImpl()->ApplyState(musicState);
        RefreshHome();

        const bool hasMedia = !media.title.empty();
        auto* home = HomePageControlImpl();
        home->SetMiniProgress(musicState.progressPercent, motionEnabled, media.isPlaying, hasMedia);
        home->SetMiniWaveActive(hasMedia && media.isPlaying && !m_isShuttingDown, motionEnabled);
    }

    void MainWindow::RefreshProductiveViews()
    {
        const auto& info = m_productiveLane->LastActivity();
        const auto& settings = m_productiveLane->Settings();
        const bool appEnabled = m_productiveLane->IsAppEnabled(info);
        ProductivityPageControlImpl()->ApplyState(lrp::ui::BuildProductivityPageState(info, settings, appEnabled));

        lrp::ui::ActivityIconRequest icon;
        if (settings.enabled && info.active && appEnabled)
        {
            icon.active = true;
            icon.processPath = info.processPath;
            icon.processName = info.processName;
            icon.curatedPath = lrp::logos::TryFindCuratedProductiveLogoPath(info);
        }
        m_productiveIconLoader->Update(icon);

        RefreshHome();
    }

    void MainWindow::RefreshCreativeViews()
    {
        const auto view = m_creativeLane->View();
        const auto& settings = m_creativeLane->Settings();
        CreativePageControlImpl()->ApplyState(lrp::ui::BuildCreativePageState(view, settings));

        // Private mode hides the app identity, icon included.
        const CreativeActivityInfo* iconSource = nullptr;
        if (settings.privacyMode != CreativePrivacyMode::Private)
        {
            if (view.hasEffective)
                iconSource = &view.effective;
            else if (view.raw.active && view.rawAllowed)
                iconSource = &view.raw;
        }

        lrp::ui::ActivityIconRequest icon;
        if (iconSource && iconSource->active)
        {
            icon.active = true;
            icon.processPath = iconSource->processPath;
            icon.processName = iconSource->processName;
            icon.curatedPath = lrp::logos::TryFindCuratedCreativeLogoPath(*iconSource);
        }
        m_creativeIconLoader->Update(icon);

        RefreshHome();
    }

    void MainWindow::RefreshHome()
    {
        if (!m_mediaLane || !m_productiveLane || !m_creativeLane)
            return;

        const auto& settings = m_settings->Current();
        const auto [position, duration] = CurrentMediaTimeline();
        const auto& productive = m_productiveLane->LastActivity();
        const auto creativeView = m_creativeLane->View();
        const bool enabled = settings.behavior.richPresenceEnabled;

        const lrp::ui::HomePageInput input{
            .richPresenceEnabled = enabled,
            .motionEnabled = IsMotionEnabled(),
            .discordConnected = m_mediaLane->IsDiscordConnected(),
            .live = enabled && m_mediaLane->IsLive(),
            .bridge = m_mediaLane->BridgeStatus(),
            .hints = m_mediaLane->Hints(),
            .nativeHostRegistrationError = lrp::browser::GetLastNativeHostRegistrationError(),
            .media = m_mediaLane->LastMedia(),
            .positionSeconds = position,
            .durationSeconds = duration,
            .mergeState = m_mediaLane->MergeState(),
            .decision = m_mediaLane->LastDecision(),
            .productive = productive,
            .productiveAppEnabled = m_productiveLane->IsAppEnabled(productive),
            .productiveSettings = m_productiveLane->Settings(),
            .creative = creativeView,
            .creativeSettings = m_creativeLane->Settings(),
        };
        HomePageControlImpl()->ApplyState(lrp::ui::BuildHomePageState(input));
    }

    void MainWindow::RefreshConnectionStatus()
    {
        if (!m_mediaLane)
            return;

        const bool connected = m_mediaLane->IsDiscordConnected();
        const bool live = connected && m_settings->Current().behavior.richPresenceEnabled && m_mediaLane->IsLive();

        RefreshHome();
        HomePageControlImpl()->SetLivePulseActive(live && !m_isShuttingDown, IsMotionEnabled());
        m_connectionBanner->Update(connected);
    }

    void MainWindow::OnProgressTick()
    {
        if (m_isShuttingDown)
            return;

        // Expires the Creativity idle hold even when the detector reports nothing new.
        m_creativeLane->Sync();
        RefreshCreativeViews();

        if (!m_settings->Current().behavior.richPresenceEnabled)
            return;

        const auto& media = m_mediaLane->LastMedia();
        SetWaveAnimationsActive(!media.title.empty() && media.isPlaying && IsMotionEnabled());
        if (!media.title.empty())
            RefreshMediaViews();

        RefreshConnectionStatus();
    }

    void MainWindow::SetWaveAnimationsActive(bool active)
    {
        const bool motionEnabled = IsMotionEnabled();
        MusicPageControlImpl()->SetSongWaveActive(active && !m_isShuttingDown, motionEnabled);
        HomePageControlImpl()->SetMiniWaveActive(active && !m_isShuttingDown, motionEnabled);
    }

    bool MainWindow::IsMotionEnabled() const
    {
        if (m_isShuttingDown)
            return false;

        bool reduceMotionRequested = m_reduceMotionRequested;
        try
        {
            reduceMotionRequested = !Windows::UI::ViewManagement::UISettings().AnimationsEnabled();
        }
        catch (...)
        {
        }

        if (reduceMotionRequested)
            return false;

        return !m_trayController.IsHiddenToTray() && !m_trayController.IsWindowIconic();
    }

    // =====================================================================
    // Diagnostics
    // =====================================================================

    void MainWindow::AppendDiagnosticLog(const std::wstring& level, const std::wstring& component, const std::wstring& message)
    {
        m_diagnosticLog.Append(level, component, message);
        RefreshDiagnosticsPanel();
    }

    void MainWindow::RefreshDiagnosticsPanel()
    {
        if (!m_windowInitialized)
            return;

        try
        {
            lrp::ui::SettingsPageState state{};
            state.diagnosticsLogText = winrt::hstring(m_diagnosticLog.JoinLines());
            SettingsPageControlImpl()->ApplyState(state);
        }
        catch (...) {}
    }
}
