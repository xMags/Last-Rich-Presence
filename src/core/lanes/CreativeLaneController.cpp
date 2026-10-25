#include "pch.h"
#include "lanes/CreativeLaneController.h"

#include "DiscordRPC.h"

#include <string>

namespace
{
    // Both lanes publish under their own Discord application, so they never compete for
    // the same activity slot; priority only matters if they ever share one.
    bool UsesSeparateCreativeDiscordApp() noexcept
    {
        return std::string(CreativePresenceManager::APP_ID) != std::string(DiscordRPC::APP_ID);
    }

    std::wstring BuildLaneSignature(const CreativeActivityInfo& info, const CreativePresenceOptions& options)
    {
        return info.appKey + L"|" +
            info.appName + L"|" +
            (options.showProjectName ? info.projectHint : std::wstring{}) + L"|" +
            (options.showWindowTitle ? info.windowTitle : std::wstring{}) + L"|" +
            std::to_wstring(static_cast<int>(options.privacyMode)) + L"|" +
            std::to_wstring(options.activityTypeOverride);
    }

    std::wstring TransitionLogMessage(const lrp::ActivityLaneTransition& transition)
    {
        return L"Creativity lane " + lrp::ToSettingString(transition.action) +
            L" (" + lrp::ToSettingString(transition.reason) + L")";
    }
}

namespace lrp::lanes
{
    CreativeLaneController::CreativeLaneController(UiPoster post, DiagnosticLogger log)
        : m_post(std::move(post))
        , m_log(std::move(log))
        , m_detector(std::make_shared<CreativeDetector>())
        , m_presence(std::make_shared<CreativePresenceManager>())
    {
        // Shutdown() clears this callback and joins the detector thread before the controller dies.
        m_detector->SetCallback([this, post = m_post](const CreativeActivityInfo& info)
        {
            post([this, info]()
            {
                OnActivity(info);
            });
        });
    }

    CreativeLaneController::~CreativeLaneController()
    {
        Shutdown();
    }

    void CreativeLaneController::SetActivityChangedCallback(std::function<void()> callback)
    {
        m_activityChanged = std::move(callback);
    }

    void CreativeLaneController::SetMediaPlayingProvider(std::function<bool()> provider)
    {
        m_isMediaPlaying = std::move(provider);
    }

    void CreativeLaneController::ApplySettings(const settings::CreativeSettings& settings)
    {
        m_settings = settings;
        m_detector->SetDetectionMode(m_settings.detectionMode);

        // A held activity for an app the user just filtered out must not linger.
        if (m_lastAcceptedActivity.active && !IsAppEnabled(m_lastAcceptedActivity))
            ClearHeldActivity();
    }

    void CreativeLaneController::SetGlobalEnabled(bool enabled)
    {
        m_globalEnabled = enabled;
    }

    void CreativeLaneController::Start()
    {
        m_detector->SetDetectionMode(m_settings.detectionMode);
        if (m_globalEnabled && m_settings.enabled)
        {
            m_detector->Start();
            m_log(L"INFO", L"creative", L"Creativity detector MVP started");
        }
        else if (!m_globalEnabled)
        {
            m_log(L"INFO", L"creative", L"Creativity detector paused (global RPC disabled)");
        }
        else
        {
            m_log(L"INFO", L"creative", L"Creativity detector disabled by settings");
        }

        if (m_globalEnabled && m_settings.enabled && !m_presenceRunning)
        {
            m_presence->Initialize();
            m_presenceRunning = true;
            m_log(L"INFO", L"creative", L"Creativity Discord RPC started (separate app ID)");
        }

        m_started = true;
        Sync();
    }

    void CreativeLaneController::ApplyRuntimeState()
    {
        m_detector->SetDetectionMode(m_settings.detectionMode);
        if (!m_started)
            return;

        if (m_settings.enabled && m_globalEnabled && !m_presenceRunning)
        {
            m_presence->Initialize();
            m_presenceRunning = true;
            m_log(L"INFO", L"creative", L"Creativity Discord RPC started (separate app ID)");
        }
        else if (!m_settings.enabled && m_presenceRunning)
        {
            m_presence->ClearCreativeActivity();
            m_presence->Shutdown();
            m_presenceRunning = false;
            ResetActivityLaneState(m_laneState);
            m_log(L"INFO", L"creative", L"Creativity Discord RPC stopped");
        }

        if (m_settings.enabled && m_globalEnabled)
        {
            m_detector->Start();
        }
        else
        {
            m_detector->Stop();
            m_lastActivity = {};
            ClearHeldActivity();
            ResetActivityLaneState(m_laneState);
        }

        Sync();
    }

    void CreativeLaneController::Sync()
    {
        if (!m_started)
            return;

        CreativeActivityInfo effective{};
        bool heldActivity = false;
        const bool hasEffectiveActivity = TryGetEffectiveActivity(effective, heldActivity);
        const bool filteredBySettings = m_lastActivity.active && !IsAppEnabled(m_lastActivity) && !heldActivity;
        const bool mediaActive = m_isMediaPlaying && m_isMediaPlaying();
        const bool suppressedByPriority =
            hasEffectiveActivity &&
            !UsesSeparateCreativeDiscordApp() &&
            ((m_settings.priority == CreativePriorityMode::PreferMedia && mediaActive) ||
             (m_settings.priority == CreativePriorityMode::Auto && mediaActive && heldActivity));
        const bool hiddenByPrivateMode =
            m_settings.privacyMode == CreativePrivacyMode::Private &&
            (m_lastActivity.active || m_lastAcceptedActivity.active);

        CreativePresenceOptions options{};
        options.showProjectName = m_settings.showProjectName;
        options.showWindowTitle = m_settings.showWindowTitle;
        options.heldActivity = heldActivity;
        options.activityTypeOverride = m_settings.activityTypeOverride;
        switch (m_settings.privacyMode)
        {
        case CreativePrivacyMode::AppOnly:
            options.privacyMode = CreativePresencePrivacyMode::AppOnly;
            break;
        case CreativePrivacyMode::Private:
            options.privacyMode = CreativePresencePrivacyMode::Private;
            break;
        default:
            options.privacyMode = CreativePresencePrivacyMode::Normal;
            break;
        }

        auto transition = ResolveActivityLaneTransition(
            m_laneState,
            m_globalEnabled,
            m_settings.enabled,
            hasEffectiveActivity && !suppressedByPriority && !hiddenByPrivateMode && !filteredBySettings,
            heldActivity,
            filteredBySettings,
            hiddenByPrivateMode,
            suppressedByPriority,
            BuildLaneSignature(effective, options),
            ActivityLaneReason::DetectorIdle);

        if (transition.shouldEnsureRunning && !m_presenceRunning)
        {
            m_presence->Initialize();
            m_presenceRunning = true;
            m_log(L"INFO", L"creative", L"Creativity Discord RPC auto-restarted");
        }

        if (!m_presenceRunning)
        {
            if (!transition.duplicate)
            {
                m_log(L"INFO", L"creative", TransitionLogMessage(transition));
                CommitActivityLaneTransition(m_laneState, transition);
            }
            return;
        }

        if (transition.duplicate)
            return;

        if (IsPublishAction(transition.action))
            m_presence->UpdateCreativeActivity(effective, options);
        else
            m_presence->ClearCreativeActivity();

        m_log(L"INFO", L"creative", TransitionLogMessage(transition));
        CommitActivityLaneTransition(m_laneState, transition);
    }

    void CreativeLaneController::Shutdown()
    {
        m_started = false;
        if (m_detector)
        {
            m_detector->SetCallback({});
            m_detector->Stop();
        }

        if (m_presence && m_presenceRunning)
        {
            m_presence->ClearCreativeActivity();
            m_presence->Shutdown();
            m_presenceRunning = false;
        }
    }

    bool CreativeLaneController::IsAppEnabled(const CreativeActivityInfo& info) const
    {
        if (!info.active || info.appKey.empty())
            return true;

        const auto& key = info.appKey;
        if (key == L"PHXS") return m_settings.photoshopEnabled;
        if (key == L"ILST") return m_settings.illustratorEnabled;
        if (key == L"PPRO") return m_settings.premiereEnabled;
        if (key == L"AEFT") return m_settings.afterEffectsEnabled;
        if (key == L"IDSN") return m_settings.inDesignEnabled;
        if (key == L"AUDT") return m_settings.auditionEnabled;
        if (key == L"AME") return m_settings.mediaEncoderEnabled;
        if (key == L"LTRM") return m_settings.lightroomEnabled;
        if (key == L"LTRC") return m_settings.lightroomClassicEnabled;
        if (key == L"AICY") return m_settings.inCopyEnabled;
        if (key == L"DRWV") return m_settings.dreamweaverEnabled;
        if (key == L"FLPR") return m_settings.animateEnabled;
        if (key == L"XD") return m_settings.xdEnabled;
        if (key == L"BRDG") return m_settings.bridgeEnabled;
        if (key == L"CHAN") return m_settings.characterAnimatorEnabled;
        if (key == L"FRSC") return m_settings.frescoEnabled;
        if (key == L"DIMN") return m_settings.dimensionEnabled;
        if (key == L"SBPT" || key == L"SBDG" || key == L"SBSM" || key == L"SBST" || key == L"SBMD")
            return m_settings.substanceEnabled;
        if (key == L"ACRO") return m_settings.acrobatEnabled;
        return m_settings.otherAdobeEnabled;
    }

    CreativeLaneView CreativeLaneController::View() const
    {
        CreativeLaneView view;
        view.raw = m_lastActivity;
        view.rawAllowed = !m_lastActivity.active || IsAppEnabled(m_lastActivity);
        view.hasEffective = TryGetEffectiveActivity(view.effective, view.held);

        if (view.held)
        {
            auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::steady_clock::now() - m_lastActiveSeenAt).count();
            if (elapsed < 0)
                elapsed = 0;
            view.heldSecondsLeft = static_cast<int>(kIdleHoldSeconds - elapsed);
            if (view.heldSecondsLeft < 0)
                view.heldSecondsLeft = 0;
        }

        return view;
    }

    DiscordRpcStatus CreativeLaneController::TransportStatus() const
    {
        return m_presence ? m_presence->GetTransportStatus() : DiscordRpcStatus{};
    }

    void CreativeLaneController::OnActivity(const CreativeActivityInfo& info)
    {
        if (!m_started)
            return;

        m_lastActivity = info;
        if (m_settings.enabled && info.active && IsAppEnabled(info))
        {
            m_lastAcceptedActivity = info;
            m_lastActiveSeenAt = std::chrono::steady_clock::now();
        }

        if (m_activityChanged)
            m_activityChanged();
        Sync();
    }

    bool CreativeLaneController::TryGetEffectiveActivity(CreativeActivityInfo& infoOut, bool& heldOut) const
    {
        infoOut = {};
        heldOut = false;

        if (!m_settings.enabled)
            return false;

        if (m_lastActivity.active && IsAppEnabled(m_lastActivity))
        {
            infoOut = m_lastActivity;
            return true;
        }

        if (m_settings.idleBehavior != CreativeIdleBehavior::HoldLast5Seconds)
            return false;

        if (!m_lastAcceptedActivity.active || !IsAppEnabled(m_lastAcceptedActivity))
            return false;

        if (m_lastActiveSeenAt.time_since_epoch().count() <= 0)
            return false;

        const auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::steady_clock::now() - m_lastActiveSeenAt);
        if (elapsed > std::chrono::seconds(kIdleHoldSeconds))
            return false;

        infoOut = m_lastAcceptedActivity;
        heldOut = true;
        return true;
    }

    void CreativeLaneController::ClearHeldActivity()
    {
        m_lastAcceptedActivity = {};
        m_lastActiveSeenAt = {};
    }
}
