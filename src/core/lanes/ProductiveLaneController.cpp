#include "pch.h"
#include "lanes/ProductiveLaneController.h"

namespace
{
    std::wstring BuildLaneSignature(const ProductiveActivityInfo& info, const ProductivePresenceOptions& options)
    {
        return info.appKey + L"|" +
            info.appName + L"|" +
            (options.showProjectName ? info.projectHint : std::wstring{}) + L"|" +
            std::to_wstring(options.activityTypeOverride);
    }

    std::wstring TransitionLogMessage(const lrp::ActivityLaneTransition& transition)
    {
        return L"Productivity lane " + lrp::ToSettingString(transition.action) +
            L" (" + lrp::ToSettingString(transition.reason) + L")";
    }
}

namespace lrp::lanes
{
    ProductiveLaneController::ProductiveLaneController(UiPoster post, DiagnosticLogger log)
        : m_post(std::move(post))
        , m_log(std::move(log))
        , m_detector(std::make_shared<ProductiveDetector>())
        , m_presence(std::make_shared<ProductivePresenceManager>())
    {
        // The detector polls on its own thread; snapshots are handled on the UI thread.
        // Shutdown() clears this callback and joins the thread before the controller dies.
        m_detector->SetCallback([this, post = m_post](const ProductiveActivityInfo& info)
        {
            post([this, info]()
            {
                OnActivity(info);
            });
        });
    }

    ProductiveLaneController::~ProductiveLaneController()
    {
        Shutdown();
    }

    void ProductiveLaneController::SetActivityChangedCallback(std::function<void()> callback)
    {
        m_activityChanged = std::move(callback);
    }

    void ProductiveLaneController::ApplySettings(const settings::ProductiveSettings& settings)
    {
        m_settings = settings;
        m_detector->SetDetectionMode(m_settings.detectionMode);
    }

    void ProductiveLaneController::SetGlobalEnabled(bool enabled)
    {
        m_globalEnabled = enabled;
    }

    void ProductiveLaneController::Start()
    {
        m_detector->SetDetectionMode(m_settings.detectionMode);
        if (m_globalEnabled && m_settings.enabled)
        {
            m_detector->Start();
            m_log(L"INFO", L"productive", L"Productive detector started");
        }
        else
        {
            m_log(L"INFO", L"productive", L"Productive detector paused by settings");
        }

        if (m_globalEnabled && m_settings.enabled && !m_presenceRunning)
        {
            m_presence->Initialize();
            m_presenceRunning = true;
            m_log(L"INFO", L"productive", L"Productive Discord RPC started (separate app ID)");
        }

        m_started = true;
        Sync();
    }

    void ProductiveLaneController::ApplyRuntimeState()
    {
        m_detector->SetDetectionMode(m_settings.detectionMode);
        if (!m_started)
            return;

        if (m_settings.enabled && m_globalEnabled && !m_presenceRunning)
        {
            m_presence->Initialize();
            m_presenceRunning = true;
            m_log(L"INFO", L"productive", L"Productive Discord RPC started (separate app ID)");
        }
        else if (!m_settings.enabled && m_presenceRunning)
        {
            m_presence->ClearProductiveActivity();
            m_presence->Shutdown();
            m_presenceRunning = false;
            ResetActivityLaneState(m_laneState);
            m_log(L"INFO", L"productive", L"Productive Discord RPC stopped");
        }

        if (m_settings.enabled && m_globalEnabled)
        {
            m_detector->Start();
        }
        else
        {
            m_detector->Stop();
            m_lastActivity = {};
            ResetActivityLaneState(m_laneState);
        }

        Sync();
    }

    void ProductiveLaneController::Sync()
    {
        if (!m_started)
            return;

        ProductivePresenceOptions options{};
        options.privacyMode = ProductivePresencePrivacyMode::Normal;
        options.showProjectName = m_settings.showProjectName;
        options.showWindowTitle = false;
        options.activityTypeOverride = m_settings.activityTypeOverride;

        const bool appEnabled = !m_lastActivity.active || IsAppEnabled(m_lastActivity);
        auto transition = ResolveActivityLaneTransition(
            m_laneState,
            m_globalEnabled,
            m_settings.enabled,
            m_lastActivity.active && appEnabled,
            false,
            m_lastActivity.active && !appEnabled,
            false,
            false,
            BuildLaneSignature(m_lastActivity, options),
            ActivityLaneReason::AppClosed);

        if (transition.shouldEnsureRunning && !m_presenceRunning)
        {
            m_presence->Initialize();
            m_presenceRunning = true;
            m_log(L"INFO", L"productive", L"Productive Discord RPC auto-restarted");
        }

        if (!m_presenceRunning)
        {
            if (!transition.duplicate)
            {
                m_log(L"INFO", L"productive", TransitionLogMessage(transition));
                CommitActivityLaneTransition(m_laneState, transition);
            }
            return;
        }

        if (transition.duplicate)
            return;

        if (IsPublishAction(transition.action))
            m_presence->UpdateProductiveActivity(m_lastActivity, options);
        else
            m_presence->ClearProductiveActivity();

        m_log(L"INFO", L"productive", TransitionLogMessage(transition));
        CommitActivityLaneTransition(m_laneState, transition);
    }

    void ProductiveLaneController::Shutdown()
    {
        m_started = false;
        if (m_detector)
        {
            m_detector->SetCallback({});
            m_detector->Stop();
        }

        if (m_presence && m_presenceRunning)
        {
            m_presence->ClearProductiveActivity();
            m_presence->Shutdown();
            m_presenceRunning = false;
        }
    }

    bool ProductiveLaneController::IsAppEnabled(const ProductiveActivityInfo& info) const
    {
        if (!info.active || info.appKey.empty())
            return true;

        if (info.appKey == L"WORD") return m_settings.wordEnabled;
        if (info.appKey == L"XCEL") return m_settings.excelEnabled;
        if (info.appKey == L"PPT") return m_settings.powerPointEnabled;
        if (info.appKey == L"ONEN") return m_settings.oneNoteEnabled;
        if (info.appKey == L"ACCS") return m_settings.accessEnabled;
        if (info.appKey == L"PUBR") return m_settings.publisherEnabled;
        if (info.appKey == L"VISI") return m_settings.visioEnabled;
        if (info.appKey == L"PROJ") return m_settings.projectEnabled;
        if (info.appKey == L"CODX") return m_settings.codexEnabled;
        return true;
    }

    DiscordRpcStatus ProductiveLaneController::TransportStatus() const
    {
        return m_presence ? m_presence->GetTransportStatus() : DiscordRpcStatus{};
    }

    void ProductiveLaneController::OnActivity(const ProductiveActivityInfo& info)
    {
        if (!m_started)
            return;

        m_lastActivity = info;
        if (m_activityChanged)
            m_activityChanged();
        Sync();
    }
}
