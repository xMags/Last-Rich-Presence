#include "pch.h"
#include "PageStateBuilders.h"

#include "SettingsModels.h"

#include <cstdio>

using winrt::hstring;

namespace
{
    std::wstring FormatSourceDebugText(const MediaInfo& info)
    {
        auto appId = info.sourceName.empty() ? L"(none)" : info.sourceName;
        auto detected = info.detectedService.empty() ? L"(none)" : info.detectedService;
        auto rule = info.detectionReason.empty() ? L"(none)" : info.detectionReason;
        auto score = std::to_wstring(info.detectionScore);

        return L"appId: " + appId +
            L"\nservice: " + detected +
            L"\nrule: " + rule +
            L"\nscore: " + score;
    }

    std::wstring BuildDetectedViaLabel(const MediaInfo& info, const std::wstring& mergeState)
    {
        if (info.title.empty())
            return L"Detected via --";

        if (mergeState == L"extension-applied" || mergeState == L"extension-synthesized")
        {
            if (info.detectionReason.find(L"timeline-fallback:detector") != std::wstring::npos)
                return L"Detected via Browser extension + Windows timeline";
            return L"Detected via Browser extension";
        }

        return L"Detected via Windows media session";
    }
}

namespace lrp::ui
{
    std::wstring FormatTime(int totalSeconds)
    {
        if (totalSeconds < 0) totalSeconds = 0;
        int hours = totalSeconds / 3600;
        int minutes = (totalSeconds % 3600) / 60;
        int seconds = totalSeconds % 60;
        wchar_t buf[16];
        if (hours > 0)
            swprintf_s(buf, L"%d:%02d:%02d", hours, minutes, seconds);
        else
            swprintf_s(buf, L"%d:%02d", minutes, seconds);
        return buf;
    }

    MusicPageState BuildMusicPageState(const MusicPageInput& input)
    {
        const auto& info = input.media;
        int positionSeconds = input.positionSeconds;
        int durationSeconds = input.durationSeconds;

        MusicPageState state{};
        state.hasMedia = !info.title.empty();
        state.isPlaying = info.isPlaying;
        state.motionEnabled = input.motionEnabled;

        if (positionSeconds < 0)
            positionSeconds = static_cast<int>(info.position.count());
        if (durationSeconds < 0)
            durationSeconds = static_cast<int>(info.duration.count());

        if (positionSeconds < 0)
            positionSeconds = 0;
        if (durationSeconds < 0)
            durationSeconds = 0;
        if (durationSeconds > 0 && positionSeconds > durationSeconds)
            positionSeconds = durationSeconds;

        state.title = state.hasMedia ? hstring(info.title) : hstring(L"Nothing playing");
        state.artist = state.hasMedia
            ? hstring(info.artist.empty() ? std::wstring(L"\x2014") : info.artist)
            : hstring(L"\x2014");
        state.albumTitle = hstring(info.albumTitle);
        state.positionText = hstring(FormatTime(positionSeconds));
        state.durationText = hstring(FormatTime(durationSeconds));
        state.playbackStateText = !state.hasMedia ? hstring(L"Idle") : hstring(info.isPlaying ? L"Playing" : L"Paused");
        if (!state.hasMedia)
        {
            const auto& decision = input.decision;
            if (!input.richPresenceEnabled)
                state.emptyStateDetail = L"Rich Presence is turned off";
            else if (decision.verdict != lrp::media::MediaVerdict::NoSessions && decision.verdict != lrp::media::MediaVerdict::Shown)
                state.emptyStateDetail = hstring(lrp::media::DescribeMediaDecision(decision));
        }
        state.showSourceBadge = input.settings.showSource && !info.sourceDisplayName.empty();
        state.sourceText = info.sourceDisplayName.empty() ? hstring(L"No source") : hstring(info.sourceDisplayName);
        state.showSourceDebug = state.showSourceBadge && input.settings.sourceDebugMode;
        state.sourceDebugText = state.showSourceDebug ? hstring(FormatSourceDebugText(info)) : hstring();

        if (durationSeconds > 0)
        {
            auto progress = (static_cast<double>(positionSeconds) / static_cast<double>(durationSeconds)) * 100.0;
            if (progress < 0.0)
                progress = 0.0;
            if (progress > 100.0)
                progress = 100.0;
            state.progressPercent = progress;
        }

        return state;
        }

    ProductivityPageState BuildProductivityPageState(
        const ProductiveActivityInfo& info,
        const settings::ProductiveSettings& settings,
        bool appEnabled)
    {
        auto buildAppLabel = [](const ProductiveActivityInfo& activity)
        {
            std::wstring label = activity.appName.empty() ? std::wstring(L"Microsoft Office") : activity.appName;
            if (!activity.appKey.empty())
                label += L" (" + activity.appKey + L")";
            return label;
        };

        auto buildProcessLabel = [](const ProductiveActivityInfo& activity)
        {
            std::wstring label = activity.processName.empty() ? std::wstring(L"None") : activity.processName;
            if (activity.processId != 0)
                label += L" (PID " + std::to_wstring(activity.processId) + L")";
            return label;
        };

        ProductivityPageState state{};
        state.settingsControlsEnabled = settings.enabled;

        bool rawActive = info.active;
        bool rawAllowed = !rawActive || appEnabled;
        bool rawFiltered = rawActive && !rawAllowed;

        if (!settings.enabled)
        {
            state.detectedAppText = L"Productive RPC disabled";
            state.detectedProjectText = L"Enable Productive RPC to publish Office activity.";
            state.detectedWindowText = L"None";
            state.detectedProcessText = L"None";
            state.runtimeSummaryText = L"Productive pipeline is disabled.";
            return state;
        }

        if (rawFiltered)
        {
            state.detectedAppText = hstring(buildAppLabel(info) + L" (filtered)");
            state.detectedProjectText = L"Enable this app in the per-app list to allow Productivity RPC.";
            state.detectedWindowText = hstring(info.windowTitle.empty() ? std::wstring(L"None") : info.windowTitle);
            state.detectedProcessText = hstring(buildProcessLabel(info));
            state.runtimeSummaryText = hstring(
                L"Detected app is blocked by Productivity per-app filters. Detection mode: " +
                lrp::settings::ProductiveDetectionModeLabel(settings.detectionMode) + L".");
            return state;
        }

        if (!info.active)
        {
            state.detectedAppText = L"Awaiting Productive Activity";
            state.detectedProjectText = L"Launch a supported Office app to update your status.";
            state.detectedWindowText = L"None";
            state.detectedProcessText = L"None";
            state.runtimeSummaryText = hstring(
                L"Waiting for supported apps (Word, Excel, PowerPoint, OneNote, Access, Publisher, Visio, Project). "
                L"Detection mode: " + lrp::settings::ProductiveDetectionModeLabel(settings.detectionMode) + L".");
            return state;
        }

        std::wstring subtitle;
        if (settings.showProjectName && !info.projectHint.empty())
            subtitle = L"Working on " + info.projectHint;
        else
            subtitle = L"Working in " + (info.appName.empty() ? std::wstring(L"Microsoft Office") : info.appName);

        state.detectedAppText = hstring(buildAppLabel(info));
        state.detectedProjectText = hstring(subtitle);
        state.detectedWindowText = hstring(info.windowTitle.empty() ? std::wstring(L"None") : info.windowTitle);
        state.detectedProcessText = hstring(buildProcessLabel(info));
        state.runtimeSummaryText = hstring(
            L"Productive detector active. Detection mode: " + lrp::settings::ProductiveDetectionModeLabel(settings.detectionMode) +
            L". Outlook, Teams, and background Office helpers are excluded.");
        return state;
        }

    CreativePageState BuildCreativePageState(const lanes::CreativeLaneView& view, const settings::CreativeSettings& settings)
    {
        const auto& info = view.raw;

        auto buildAppLabel = [](const CreativeActivityInfo& activity)
        {
            std::wstring label = activity.appName.empty() ? std::wstring(L"Adobe creativity app") : activity.appName;
            if (!activity.appKey.empty())
                label += L" (" + activity.appKey + L")";
            return label;
        };

        auto buildProcessLabel = [](const CreativeActivityInfo& activity)
        {
            std::wstring label = activity.processName.empty() ? std::wstring(L"--") : activity.processName;
            if (activity.processId != 0)
                label += L" (PID " + std::to_wstring(activity.processId) + L")";
            return label;
        };

        CreativePageState state{};
        state.settingsControlsEnabled = settings.enabled;

        std::wstring policySummary =
            L"Priority: " + lrp::settings::CreativePriorityModeLabel(settings.priority) +
            L" | Detection: " + lrp::settings::CreativeDetectionModeLabel(settings.detectionMode) +
            L" | Privacy: " + lrp::settings::CreativePrivacyModeLabel(settings.privacyMode) +
            L" | Idle: " + lrp::settings::CreativeIdleBehaviorLabel(settings.idleBehavior) + L". ";

        if (!settings.enabled)
        {
            state.mvpHeadlineText = L"Creativity RPC (disabled)";
            state.mvpSummaryText = hstring(
                policySummary +
                L"Creativity detector/pipeline is disabled. Settings are preserved and can be re-enabled later.");
            state.detectedAppText = L"Disabled";
            state.detectedProjectText = L"Creativity detection is turned off.";
            state.detectedWindowText = L"--";
            state.detectedProcessText = L"--";
            return state;
        }

        bool rawActive = info.active;
        bool rawAllowed = view.rawAllowed;
        bool rawFiltered = rawActive && !rawAllowed;

        const CreativeActivityInfo& displayInfo = view.effective;
        bool showDisplay = view.hasEffective;
        bool showingHeld = view.held;
        bool clearImmediatelyMode = !(rawActive && rawAllowed) &&
            settings.idleBehavior == CreativeIdleBehavior::ClearImmediately;

        if (!showDisplay)
        {
            std::wstring headline = L"Creativity RPC (MVP detector idle)";
            std::wstring summary = policySummary;

            if (rawFiltered)
            {
                headline = L"Creativity RPC (filtered by app settings)";
                summary += L"An Adobe app is detected but blocked by your per-app Creativity filter list.";

                if (settings.privacyMode == CreativePrivacyMode::Private)
                {
                    state.detectedAppText = L"Creativity activity hidden";
                    state.detectedProjectText = L"(Filtered and hidden by privacy mode)";
                    state.detectedWindowText = L"--";
                    state.detectedProcessText = L"--";
                }
                else if (settings.privacyMode == CreativePrivacyMode::AppOnly)
                {
                    state.detectedAppText = hstring(buildAppLabel(info) + L" (filtered)");
                    state.detectedProjectText = L"(Hidden by privacy mode)";
                    state.detectedWindowText = L"(Hidden by privacy mode)";
                    state.detectedProcessText = L"(Hidden by privacy mode)";
                }
                else
                {
                    state.detectedAppText = hstring(buildAppLabel(info) + L" (filtered)");
                    state.detectedProjectText = L"Enable this app in the per-app list to allow Creativity RPC.";
                    state.detectedWindowText = hstring(
                        settings.showWindowTitle && !info.windowTitle.empty()
                            ? info.windowTitle
                            : std::wstring(L"(Hidden by setting)"));
                    state.detectedProcessText = hstring(buildProcessLabel(info));
                }
            }
            else if (clearImmediatelyMode)
            {
                headline = L"Creativity RPC (idle - clear mode)";
                summary += L"No supported app detected. Creativity activity clears immediately.";
                state.detectedAppText = L"Awaiting Creative Activity";
                state.detectedProjectText = L"Creativity preview is idle.";
                state.detectedWindowText = L"None";
                state.detectedProcessText = L"None";
            }
            else
            {
                summary += L"Listening for supported apps. Detector remains isolated from the current media pipeline.";
                state.detectedAppText = L"Awaiting Creative Activity";
                state.detectedProjectText = L"Launch a supported app to update your status.";
                state.detectedWindowText = L"None";
                state.detectedProcessText = L"None";
            }

            state.mvpHeadlineText = hstring(headline);
            state.mvpSummaryText = hstring(summary);
            return state;
        }

        std::wstring headline = showingHeld
            ? std::wstring(L"Creativity RPC (holding last activity)")
            : std::wstring(L"Creativity RPC (MVP detector active)");
        std::wstring summary = policySummary;
        if (showingHeld)
        {
            int secondsLeft = view.heldSecondsLeft;
            summary += L"Holding the last allowed Creativity activity for " + std::to_wstring(secondsLeft) + L"s.";
            if (rawFiltered)
                summary += L" Current detected Adobe app is filtered.";
            else if (!rawActive)
                summary += L" No Adobe app is currently detected.";
        }
        else
        {
            summary += L"Adobe app detected natively. Creativity settings are active, but Discord publishing remains separate from the media pipeline for now.";
        }

        state.mvpHeadlineText = hstring(headline);
        state.mvpSummaryText = hstring(summary);

        if (settings.privacyMode == CreativePrivacyMode::Private)
        {
            state.detectedAppText = L"Creativity activity hidden";
            state.detectedProjectText = L"(Private mode)";
            state.detectedWindowText = L"(Private mode)";
            state.detectedProcessText = L"(Private mode)";
            return state;
        }

        std::wstring appLabel = buildAppLabel(displayInfo);
        if (showingHeld)
            appLabel += L" (held)";

        if (settings.privacyMode == CreativePrivacyMode::AppOnly)
        {
            state.detectedAppText = hstring(appLabel);
            state.detectedProjectText = L"(Hidden by privacy mode)";
            state.detectedWindowText = L"(Hidden by privacy mode)";
            state.detectedProcessText = L"(Hidden by privacy mode)";
            return state;
        }

        std::wstring projectText;
        if (!settings.showProjectName)
            projectText = L"(Hidden by setting)";
        else if (displayInfo.projectHint.empty())
            projectText = L"(No project title heuristic)";
        else
            projectText = displayInfo.projectHint;

        std::wstring windowText;
        if (!settings.showWindowTitle)
            windowText = L"(Hidden by debug setting)";
        else if (displayInfo.windowTitle.empty())
            windowText = L"--";
        else
            windowText = displayInfo.windowTitle;

        state.detectedAppText = hstring(appLabel);
        state.detectedProjectText = hstring(projectText);
        state.detectedWindowText = hstring(windowText);
        state.detectedProcessText = hstring(buildProcessLabel(displayInfo));
        return state;
        }

    HomePageState BuildHomePageState(const HomePageInput& in)
    {
        const auto& media = in.media;
        int positionSeconds = in.positionSeconds;
        int durationSeconds = in.durationSeconds;

        auto buildProductiveAppLabel = [](const ProductiveActivityInfo& activity)
        {
            std::wstring label = activity.appName.empty() ? std::wstring(L"Microsoft Office") : activity.appName;
            if (!activity.appKey.empty())
                label += L" (" + activity.appKey + L")";
            return label;
        };

        auto buildProductiveProcessLabel = [](const ProductiveActivityInfo& activity)
        {
            std::wstring label = activity.processName.empty() ? std::wstring(L"None") : activity.processName;
            if (activity.processId != 0)
                label += L" (PID " + std::to_wstring(activity.processId) + L")";
            return label;
        };

        auto buildCreativeAppLabel = [](const CreativeActivityInfo& activity)
        {
            std::wstring label = activity.appName.empty() ? std::wstring(L"Adobe creativity app") : activity.appName;
            if (!activity.appKey.empty())
                label += L" (" + activity.appKey + L")";
            return label;
        };

        auto buildCreativeProcessLabel = [](const CreativeActivityInfo& activity)
        {
            std::wstring label = activity.processName.empty() ? std::wstring(L"--") : activity.processName;
            if (activity.processId != 0)
                label += L" (PID " + std::to_wstring(activity.processId) + L")";
            return label;
        };

        auto productiveDetectedViaLabel = [&in]() -> std::wstring
        {
            switch (in.productiveSettings.detectionMode)
            {
            case ProductiveDetectionMode::ForegroundOnly:
                return L"Detected via foreground window";
            case ProductiveDetectionMode::VisibleWindowOnly:
                return L"Detected via visible Office window";
            default:
                return L"Detected via foreground + fallback";
            }
        };

        auto creativeDetectedViaLabel = [&in]() -> std::wstring
        {
            switch (in.creativeSettings.detectionMode)
            {
            case CreativeDetectionMode::ForegroundOnly:
                return L"Detected via foreground window";
            case CreativeDetectionMode::VisibleWindowOnly:
                return L"Detected via visible Adobe window";
            default:
                return L"Detected via foreground + fallback";
            }
        };

        HomePageState state{};
        state.richPresenceEnabled = in.richPresenceEnabled;
        state.motionEnabled = in.motionEnabled;

        const bool connected = in.discordConnected;
        const bool bridgeStarted = in.bridge.started;
        const bool bridgeBinding = in.bridge.binding;
        const bool extensionConnected = in.hints.extensionConnected;
        const bool hasHint = in.hints.hasFreshHint;
        const int64_t hintAgeSeconds = hasHint
            ? std::chrono::duration_cast<std::chrono::seconds>(in.hints.hintAge).count()
            : int64_t(-1);

        if (!in.richPresenceEnabled)
        {
            state.statusText = L"Disabled";
            state.statusSubtext = L"Rich Presence is off";
            state.healthText = L"Discord: OFF | Extension: OFF | Hint age: --";
            state.statusIndicatorBrushKey = L"StatusDisconnectedBrush";
            state.showLiveBadge = false;
            state.extensionText = L"Browser hints paused";
            state.extensionSubtext = L"Rich Presence is disabled.";
            state.extensionIndicatorBrushKey = L"StatusDisconnectedBrush";
        }
        else
        {
            state.statusIndicatorBrushKey = connected ? L"StatusConnectedBrush" : L"StatusConnectingBrush";
            state.statusText = connected ? L"Connected to Discord" : L"Connecting to Discord...";
            state.statusSubtext = connected ? L"Rich Presence is active" : L"Waiting for Discord client";
            const auto& nativeHostRegistrationError = in.nativeHostRegistrationError;

            if (extensionConnected)
            {
                state.extensionIndicatorBrushKey = L"StatusConnectedBrush";
                state.extensionText = L"Browser extension";
                state.extensionSubtext = hasHint ? L"Receiving hints" : L"Connected and ready";
            }
            else if (bridgeStarted || bridgeBinding)
            {
                state.extensionIndicatorBrushKey = L"StatusConnectingBrush";
                state.extensionText = L"Native host waiting";
                state.extensionSubtext = L"Open a supported browser tab";
            }
            else
            {
                state.extensionIndicatorBrushKey = L"StatusDisconnectedBrush";
                state.extensionText = L"Native host offline";
                state.extensionSubtext = nativeHostRegistrationError.empty()
                    ? L"Restart the app to refresh native-host registration"
                    : (L"Registration refresh failed: " + nativeHostRegistrationError);
            }

            auto discordHealth = connected ? L"OK" : L"WAIT";
            auto bridgeHealth = extensionConnected ? L"OK" : ((bridgeStarted || bridgeBinding) ? L"INIT" : L"DOWN");
            auto hintAgeText = (hasHint && hintAgeSeconds >= 0)
                ? (std::to_wstring(hintAgeSeconds) + L"s")
                : std::wstring(L"--");
            state.healthText = hstring(
                std::wstring(L"Discord: ") + discordHealth +
                L" | Extension: " + bridgeHealth +
                L" | Hint age: " + hintAgeText);

            state.showLiveBadge = connected && in.live;
        }

        if (!media.title.empty())
        {
            if (positionSeconds < 0)
                positionSeconds = static_cast<int>(media.position.count());
            if (durationSeconds < 0)
                durationSeconds = static_cast<int>(media.duration.count());
            if (positionSeconds < 0)
                positionSeconds = 0;
            if (durationSeconds < 0)
                durationSeconds = 0;
            if (durationSeconds > 0 && positionSeconds > durationSeconds)
                positionSeconds = durationSeconds;

            state.sourceValue = hstring(media.sourceDisplayName.empty() ? std::wstring(L"Unknown source") : media.sourceDisplayName);
            state.sourceSubtext = hstring(media.sourceName.empty() ? std::wstring(L"Detected via Windows Media Controls") : media.sourceName);
            state.detectedViaText = hstring(BuildDetectedViaLabel(media, in.mergeState));
            state.miniTitle = hstring(media.title);
            state.miniArtist = hstring(media.artist.empty() ? std::wstring(L"\x2014") : media.artist);
            state.miniTimerText = hstring(FormatTime(positionSeconds) + L" / " + FormatTime(durationSeconds > 0 ? durationSeconds : 0));
            state.miniStatusGlyph = media.isPlaying ? L"\xE768" : L"\xE769";
            state.miniStatusText = media.isPlaying ? L"Live" : L"Paused";
            state.miniStatusBrushKey = media.isPlaying ? L"AccentTextFillColorPrimaryBrush" : L"TextFillColorSecondaryBrush";
            state.showPausedChip = !media.isPlaying;
        }
        else if (!in.richPresenceEnabled)
        {
            state.miniStatusGlyph = L"\xE711";
            state.miniStatusText = L"Off";
            state.miniStatusBrushKey = L"TextFillColorSecondaryBrush";
        }
        else
        {
            const auto& decision = in.decision;
            if (decision.verdict != lrp::media::MediaVerdict::NoSessions && decision.verdict != lrp::media::MediaVerdict::Shown)
            {
                state.sourceValue = L"Hidden from Discord";
                state.sourceSubtext = hstring(lrp::media::DescribeMediaDecision(decision));
            }
        }

        const auto& rawProductive = in.productive;
        bool productiveRawActive = rawProductive.active;
        bool productiveRawAllowed = !productiveRawActive || in.productiveAppEnabled;
        bool productiveRawFiltered = productiveRawActive && !productiveRawAllowed;

        if (!in.richPresenceEnabled)
        {
            state.productiveTitle = L"Rich Presence is off";
            state.productiveSubtitle = L"Enable Rich Presence to run the Productive detector.";
            state.productiveWindowText = L"None";
            state.productiveProcessText = L"None";
            state.productiveStatusText = L"Paused";
            state.productiveStatusGlyph = L"\xE769";
            state.productiveStatusBrushKey = L"TextFillColorSecondaryBrush";
            state.productiveSourceValue = L"Productivity pipeline paused";
            state.productiveSourceSubtext = L"Rich Presence is disabled.";
            state.productiveDetectedViaText = L"Detected via --";
            state.productiveDetectorText = L"Productivity detector paused";
            state.productiveDetectorSubtext = L"Enable Rich Presence to resume.";
            state.productiveDetectorBrushKey = L"StatusDisconnectedBrush";
        }
        else if (!in.productiveSettings.enabled)
        {
            state.productiveTitle = L"Productive RPC disabled";
            state.productiveSubtitle = L"Turn on Productive RPC in the Productive section.";
            state.productiveWindowText = L"None";
            state.productiveProcessText = L"None";
            state.productiveStatusText = L"Disabled";
            state.productiveStatusGlyph = L"\xE711";
            state.productiveStatusBrushKey = L"TextFillColorSecondaryBrush";
            state.productiveSourceValue = L"Productivity source disabled";
            state.productiveSourceSubtext = L"Turn on Productive RPC in Productive settings.";
            state.productiveDetectedViaText = L"Detected via --";
            state.productiveDetectorText = L"Productivity detector off";
            state.productiveDetectorSubtext = L"Productive pipeline toggle is off.";
            state.productiveDetectorBrushKey = L"StatusDisconnectedBrush";
        }
        else if (productiveRawFiltered)
        {
            auto filteredLabel = buildProductiveAppLabel(rawProductive);
            state.productiveTitle = hstring(filteredLabel + L" (filtered)");
            state.productiveSubtitle = L"Enable this app in Productivity filters to allow activity.";
            state.productiveWindowText = hstring(rawProductive.windowTitle.empty() ? std::wstring(L"None") : rawProductive.windowTitle);
            state.productiveProcessText = hstring(buildProductiveProcessLabel(rawProductive));
            state.productiveStatusText = L"Filtered";
            state.productiveStatusGlyph = L"\xE711";
            state.productiveStatusBrushKey = L"TextFillColorSecondaryBrush";
            state.productiveSourceValue = hstring(filteredLabel + L" (filtered)");
            state.productiveSourceSubtext = L"Blocked by your Productivity per-app filters.";
            state.productiveDetectedViaText = hstring(productiveDetectedViaLabel());
            state.productiveDetectorText = L"Productivity detector filtering";
            state.productiveDetectorSubtext = L"App blocked by your Productivity app filter.";
            state.productiveDetectorBrushKey = L"StatusConnectingBrush";
        }
        else if (!productiveRawActive)
        {
            state.productiveTitle = L"Awaiting Productive Activity";
            state.productiveSubtitle = L"Launch a supported Office app to update your status.";
            state.productiveWindowText = L"None";
            state.productiveProcessText = L"None";
            state.productiveStatusText = L"Waiting";
            state.productiveStatusGlyph = L"\xE160";
            state.productiveStatusBrushKey = L"TextFillColorSecondaryBrush";
            state.productiveSourceValue = L"No active productivity source";
            state.productiveSourceSubtext = L"Waiting for supported apps...";
            state.productiveDetectedViaText = hstring(productiveDetectedViaLabel());
            state.productiveDetectorText = L"Productivity detector waiting";
            state.productiveDetectorSubtext = L"Waiting for supported apps...";
            state.productiveDetectorBrushKey = L"StatusConnectingBrush";
        }
        else
        {
            std::wstring subtitle;
            if (in.productiveSettings.showProjectName && !rawProductive.projectHint.empty())
                subtitle = L"Working on " + rawProductive.projectHint;
            else
                subtitle = L"Working in " + (rawProductive.appName.empty() ? std::wstring(L"Microsoft Office") : rawProductive.appName);

            auto appLabel = buildProductiveAppLabel(rawProductive);
            state.productiveTitle = hstring(appLabel);
            state.productiveSubtitle = hstring(subtitle);
            state.productiveWindowText = hstring(rawProductive.windowTitle.empty() ? std::wstring(L"None") : rawProductive.windowTitle);
            state.productiveProcessText = hstring(buildProductiveProcessLabel(rawProductive));
            state.productiveStatusText = L"Active";
            state.productiveStatusGlyph = L"\xE768";
            state.productiveStatusBrushKey = L"AccentTextFillColorPrimaryBrush";
            state.productiveSourceValue = hstring(appLabel);
            state.productiveSourceSubtext = L"Publishing current Office app.";
            state.productiveDetectedViaText = hstring(productiveDetectedViaLabel());
            state.productiveDetectorText = L"Productivity detector active";
            state.productiveDetectorSubtext = hstring(L"Mode: " + lrp::settings::ProductiveDetectionModeLabel(in.productiveSettings.detectionMode));
            state.productiveDetectorBrushKey = L"StatusConnectedBrush";
        }

        const auto& rawCreative = in.creative.raw;
        bool creativeRawActive = rawCreative.active;
        bool creativeRawAllowed = in.creative.rawAllowed;
        bool creativeRawFiltered = creativeRawActive && !creativeRawAllowed;
        bool clearImmediatelyMode = (in.creativeSettings.idleBehavior == CreativeIdleBehavior::ClearImmediately);

        const CreativeActivityInfo& displayCreative = in.creative.effective;
        const bool showingHeld = in.creative.held;
        const bool showDisplay = in.creative.hasEffective;

        if (!in.richPresenceEnabled)
        {
            state.creativeTitle = L"Rich Presence is off";
            state.creativeSubtitle = L"Enable Rich Presence to run the Creativity detector.";
            state.creativeWindowText = L"--";
            state.creativeProcessText = L"--";
            state.creativeStatusText = L"Paused";
            state.creativeStatusGlyph = L"\xE769";
            state.creativeStatusBrushKey = L"TextFillColorSecondaryBrush";
            state.creativeSourceValue = L"Creativity pipeline paused";
            state.creativeSourceSubtext = L"Rich Presence is disabled.";
            state.creativeDetectedViaText = L"Detected via --";
            state.creativeDetectorText = L"Creativity detector paused";
            state.creativeDetectorSubtext = L"Enable Rich Presence to resume.";
            state.creativeDetectorBrushKey = L"StatusDisconnectedBrush";
        }
        else if (!in.creativeSettings.enabled)
        {
            state.creativeTitle = L"Creativity RPC disabled";
            state.creativeSubtitle = L"Turn on Creativity RPC in the Creativity section.";
            state.creativeWindowText = L"--";
            state.creativeProcessText = L"--";
            state.creativeStatusText = L"Disabled";
            state.creativeStatusGlyph = L"\xE711";
            state.creativeStatusBrushKey = L"TextFillColorSecondaryBrush";
            state.creativeSourceValue = L"Creativity source disabled";
            state.creativeSourceSubtext = L"Turn on Creativity RPC in Creativity settings.";
            state.creativeDetectedViaText = L"Detected via --";
            state.creativeDetectorText = L"Creativity detector off";
            state.creativeDetectorSubtext = L"Creativity pipeline toggle is off.";
            state.creativeDetectorBrushKey = L"StatusDisconnectedBrush";
        }
        else if (!showDisplay)
        {
            if (creativeRawFiltered)
            {
                state.creativeStatusText = L"Filtered";
                state.creativeStatusGlyph = L"\xE711";
                state.creativeStatusBrushKey = L"TextFillColorSecondaryBrush";
                if (in.creativeSettings.privacyMode == CreativePrivacyMode::Private)
                {
                    state.creativeTitle = L"Creativity activity hidden";
                    state.creativeSubtitle = L"(Filtered and hidden by privacy mode)";
                    state.creativeWindowText = L"--";
                    state.creativeProcessText = L"--";
                    state.creativeSourceValue = L"Filtered creativity app";
                    state.creativeSourceSubtext = L"Hidden by privacy mode.";
                }
                else if (in.creativeSettings.privacyMode == CreativePrivacyMode::AppOnly)
                {
                    auto appLabel = buildCreativeAppLabel(rawCreative) + L" (filtered)";
                    state.creativeTitle = hstring(appLabel);
                    state.creativeSubtitle = L"Filtered by your per-app Creativity settings.";
                    state.creativeWindowText = L"(Hidden by privacy mode)";
                    state.creativeProcessText = L"(Hidden by privacy mode)";
                    state.creativeSourceValue = hstring(appLabel);
                    state.creativeSourceSubtext = L"Blocked by your per-app Creativity filters.";
                }
                else
                {
                    std::wstring windowText =
                        (in.creativeSettings.showWindowTitle && !rawCreative.windowTitle.empty())
                            ? rawCreative.windowTitle
                            : std::wstring(L"(Hidden by setting)");
                    state.creativeTitle = hstring(buildCreativeAppLabel(rawCreative) + L" (filtered)");
                    state.creativeSubtitle = L"Enable this app in Creativity filters to allow activity.";
                    state.creativeWindowText = hstring(windowText);
                    state.creativeProcessText = hstring(buildCreativeProcessLabel(rawCreative));
                    state.creativeSourceValue = hstring(buildCreativeAppLabel(rawCreative) + L" (filtered)");
                    state.creativeSourceSubtext = L"Enable this app in Creativity filters.";
                }
                state.creativeDetectedViaText = hstring(creativeDetectedViaLabel());
                state.creativeDetectorText = L"Creativity detector filtering";
                state.creativeDetectorSubtext = L"App blocked by your Creativity app filter.";
                state.creativeDetectorBrushKey = L"StatusConnectingBrush";
            }
            else if (clearImmediatelyMode)
            {
                state.creativeTitle = L"Awaiting Creative Activity";
                state.creativeSubtitle = L"No supported app detected (clear mode).";
                state.creativeWindowText = L"None";
                state.creativeProcessText = L"None";
                state.creativeStatusText = L"Idle";
                state.creativeStatusGlyph = L"\xE160";
                state.creativeStatusBrushKey = L"TextFillColorSecondaryBrush";
                state.creativeSourceValue = L"No active creativity source";
                state.creativeSourceSubtext = L"Clear mode: idle source is cleared immediately.";
                state.creativeDetectedViaText = hstring(creativeDetectedViaLabel());
                state.creativeDetectorText = L"Creativity detector idle";
                state.creativeDetectorSubtext = L"Waiting for supported apps...";
                state.creativeDetectorBrushKey = L"StatusDisconnectedBrush";
            }
            else
            {
                state.creativeTitle = L"Awaiting Creative Activity";
                state.creativeSubtitle = L"Launch a supported app to update your status.";
                state.creativeWindowText = L"None";
                state.creativeProcessText = L"None";
                state.creativeStatusText = L"Waiting";
                state.creativeStatusGlyph = L"\xE160";
                state.creativeStatusBrushKey = L"TextFillColorSecondaryBrush";
                state.creativeSourceValue = L"No active creativity source";
                state.creativeSourceSubtext = L"Hold mode: waits before clearing recent app.";
                state.creativeDetectedViaText = hstring(creativeDetectedViaLabel());
                state.creativeDetectorText = L"Creativity detector waiting";
                state.creativeDetectorSubtext = L"Waiting for supported apps...";
                state.creativeDetectorBrushKey = L"StatusConnectingBrush";
            }
        }
        else if (in.creativeSettings.privacyMode == CreativePrivacyMode::Private)
        {
            state.creativeTitle = L"Creativity activity hidden";
            state.creativeSubtitle = L"Private mode is enabled.";
            state.creativeWindowText = L"(Private mode)";
            state.creativeProcessText = L"(Private mode)";
            state.creativeStatusText = L"Private";
            state.creativeStatusGlyph = L"\xE72E";
            state.creativeStatusBrushKey = L"TextFillColorSecondaryBrush";
            state.creativeSourceValue = L"Creativity source hidden";
            state.creativeSourceSubtext = L"Private mode is enabled.";
            state.creativeDetectedViaText = hstring(creativeDetectedViaLabel());
            state.creativeDetectorText = L"Creativity detector active";
            state.creativeDetectorSubtext = L"Activity captured, details hidden.";
            state.creativeDetectorBrushKey = L"StatusConnectedBrush";
        }
        else
        {
            auto appLabel = buildCreativeAppLabel(displayCreative);
            if (showingHeld)
                appLabel += L" (held)";

            state.creativeStatusText = showingHeld ? L"Held" : L"Active";
            state.creativeStatusGlyph = showingHeld ? L"\xE823" : L"\xE768";
            state.creativeStatusBrushKey = L"AccentTextFillColorPrimaryBrush";
            state.creativeDetectedViaText = hstring(creativeDetectedViaLabel());

            if (in.creativeSettings.privacyMode == CreativePrivacyMode::AppOnly)
            {
                state.creativeTitle = hstring(appLabel);
                state.creativeSubtitle = L"(Details hidden by privacy mode)";
                state.creativeWindowText = L"(Hidden by privacy mode)";
                state.creativeProcessText = L"(Hidden by privacy mode)";
                state.creativeSourceValue = hstring(appLabel);
                state.creativeSourceSubtext = L"App-only privacy hides project and window details.";
            }
            else
            {
                std::wstring projectText;
                if (!in.creativeSettings.showProjectName)
                    projectText = L"(Hidden by setting)";
                else if (displayCreative.projectHint.empty())
                    projectText = L"(No project title heuristic)";
                else
                    projectText = displayCreative.projectHint;

                std::wstring windowText;
                if (!in.creativeSettings.showWindowTitle)
                    windowText = L"(Hidden by debug setting)";
                else if (displayCreative.windowTitle.empty())
                    windowText = L"--";
                else
                    windowText = displayCreative.windowTitle;

                state.creativeTitle = hstring(appLabel);
                state.creativeSubtitle = hstring(projectText);
                state.creativeWindowText = hstring(windowText);
                state.creativeProcessText = hstring(buildCreativeProcessLabel(displayCreative));
                state.creativeSourceValue = hstring(appLabel);
                state.creativeSourceSubtext = hstring(
                    showingHeld ? std::wstring(L"Holding last detected Adobe app.") : std::wstring(L"Publishing current Adobe app."));
            }

            state.creativeDetectorText = showingHeld ? L"Creativity detector holding" : L"Creativity detector active";
            state.creativeDetectorSubtext = hstring(
                L"Mode: " + lrp::settings::CreativeDetectionModeLabel(in.creativeSettings.detectionMode) +
                L" | Idle: " + lrp::settings::CreativeIdleBehaviorLabel(in.creativeSettings.idleBehavior));
            state.creativeDetectorBrushKey = showingHeld ? L"StatusConnectingBrush" : L"StatusConnectedBrush";
        }

        return state;
        }
}
