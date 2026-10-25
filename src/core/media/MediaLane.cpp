#include "pch.h"
#include "media/MediaLane.h"

#include "BrowserNativeMessaging.h"
#include "TextUtilities.h"
#include "media/BrowserHintParser.h"

namespace
{
    constexpr auto kLiveBadgeGrace = std::chrono::seconds(4);

    std::wstring BuildBridgeStateSummary(const lrp::media::BrowserHintSnapshot& hints)
    {
        const auto hintAgeMs = hints.hasFreshHint
            ? std::chrono::duration_cast<std::chrono::milliseconds>(hints.hintAge).count()
            : int64_t(-1);

        return
            L"ext=" + std::wstring(hints.extensionConnected ? L"1" : L"0") +
            L", hasHint=" + std::wstring(hints.hasFreshHint ? L"1" : L"0") +
            L", lastSeq=" + std::to_wstring(hints.lastAcceptedSequence) +
            L", hintAgeMs=" + std::to_wstring(hintAgeMs);
    }
}

namespace lrp::media
{
    MediaLane::MediaLane(UiPoster post, DiagnosticLogger log)
        : m_post(std::move(post))
        , m_log(std::move(log))
        , m_detector(std::make_shared<MediaDetector>())
        , m_presence(std::make_shared<PresenceManager>())
    {
        m_controller.SetDecisionCallback([this](const MediaDecision& decision)
        {
            OnDecision(decision);
        });

        // Runs on thread-pool threads; the controller is UI-thread only. Shutdown() clears
        // this callback and stops the detector before the lane is destroyed.
        m_detector->SetCallback([this, post = m_post](MediaSessionUpdate update)
        {
            post([this, update = std::move(update)]() mutable
            {
                if (m_shutdown || !m_enabled)
                    return;
                m_controller.UpdateSessions(std::move(update));
            });
        });
    }

    MediaLane::~MediaLane()
    {
        Shutdown();
    }

    void MediaLane::SetMediaChangedCallback(MediaChangedCallback callback)
    {
        m_mediaChanged = std::move(callback);
    }

    void MediaLane::SetPreferencesChangedCallback(MediaLaneController::PreferencesChangedCallback callback)
    {
        m_controller.SetPreferencesChangedCallback(std::move(callback));
    }

    void MediaLane::ApplySettings(const settings::MediaSettings& settings)
    {
        m_presence->SetShowTimestamps(settings.showTimestamps);
        m_presence->SetShowSource(settings.showSource);
        m_presence->SetShowPaused(settings.showPaused);
        m_presence->SetShowAlbumArt(settings.showAlbumArt);
        m_presence->SetShowIdleStatus(settings.showDefaultIdleStatus);
        m_presence->SetSuppressBrowserAlbumArt(settings.suppressBrowserAlbumArt);
        m_presence->SetActivityTypeOverride(settings.activityTypeOverride);

        m_controller.SetPreferences(settings.sources);

        PrivacyFilterOptions privacy;
        privacy.sensitiveKeywordFilter = settings.sensitiveKeywordFilter;
        privacy.blockedTerms = ParseDelimitedTerms(settings.blockedAppSiteTermsRaw);
        m_controller.SetPrivacyOptions(std::move(privacy));
    }

    void MediaLane::Start(bool richPresenceEnabled)
    {
        m_enabled = richPresenceEnabled;
        if (m_enabled)
        {
            m_detector->Start();
            m_presence->Initialize();
        }

        // Runs on the pipe worker thread: parse, store, then hop to the UI thread only
        // when the stored hint actually changed (keep-alives are absorbed here).
        m_pipeServer.Start([this, post = m_post, hintStore = &m_hintStore](const std::string& payload, std::wstring& error)
        {
            BrowserHintMessage message;
            if (!TryParseBrowserHintPayload(payload, message, error))
                return false;

            if (hintStore->Accept(std::move(message), std::chrono::steady_clock::now()) == BrowserHintStore::AcceptResult::Updated)
            {
                post([this]()
                {
                    Reevaluate();
                });
            }
            return true;
        });

        m_log(L"INFO", L"bridge", L"Browser native-host transport started");
        const auto registrationError = browser::GetLastNativeHostRegistrationError();
        if (!registrationError.empty())
            m_log(L"WARN", L"bridge", L"Browser native-host registration refresh failed: " + registrationError);
    }

    void MediaLane::SetRichPresenceEnabled(bool enabled)
    {
        m_enabled = enabled;
        if (enabled)
        {
            m_detector->Start();
            if (!m_presence->IsConnected())
                m_presence->Initialize();
            return;
        }

        m_detector->Stop();
        m_controller.Reset();
        m_presence->ClearPresence();
        m_lastPushPlaying = false;
        m_lastMedia = {};
        if (m_mediaChanged)
            m_mediaChanged(m_lastMedia);
    }

    void MediaLane::Reevaluate()
    {
        if (m_enabled && !m_shutdown)
            m_controller.Reevaluate();
    }

    void MediaLane::RefreshPresence()
    {
        if (m_enabled)
            m_presence->RefreshPresence();
        else
            m_presence->ClearPresence();
    }

    void MediaLane::Shutdown()
    {
        if (m_shutdown)
            return;
        m_shutdown = true;

        m_detector->SetCallback({});
        m_detector->Stop();
        m_presence->Shutdown();

        m_pipeServer.Stop();
        m_hintStore.Reset();
        m_log(L"INFO", L"bridge", L"Browser native-host transport stopped");
    }

    bool MediaLane::IsDiscordConnected() const
    {
        return m_presence->IsConnected();
    }

    DiscordRpcStatus MediaLane::TransportStatus() const
    {
        return m_presence->GetTransportStatus();
    }

    BrowserHintSnapshot MediaLane::Hints() const
    {
        return m_hintStore.Snapshot(std::chrono::steady_clock::now());
    }

    BrowserHintPipeServer::Status MediaLane::BridgeStatus() const
    {
        return m_pipeServer.GetStatus();
    }

    bool MediaLane::IsLive() const
    {
        const bool activePlayback = !m_lastMedia.title.empty() && m_lastMedia.isPlaying;
        const bool recentPush = m_lastPushPlaying && (std::chrono::steady_clock::now() - m_lastPushAt) <= kLiveBadgeGrace;
        return activePlayback || recentPush;
    }

    bool MediaLane::TryGetLiveTimeline(const MediaInfo& media, int& positionOut, int& durationOut) const
    {
        const auto clock = MergeClock::Now();
        return TryGetLiveHintTimeline(media, m_hintStore.Snapshot(clock.steadyNow), clock, positionOut, durationOut);
    }

    void MediaLane::OnDecision(const MediaDecision& decision)
    {
        if (!m_enabled || m_shutdown)
            return;

        const MediaInfo media = decision.media.value_or(MediaInfo{});
        m_mergeState = MergeModeToText(decision.mode);

        auto logKey = m_mergeState + L"|" + MediaVerdictToText(decision.verdict) + L"|" + decision.subject;
        if (logKey != m_lastLogKey)
        {
            m_lastLogKey = std::move(logKey);

            std::wstring message = L"mode=" + m_mergeState + L", verdict=" + MediaVerdictToText(decision.verdict);
            if (!decision.subject.empty())
                message += L", source=" + decision.subject;
            if (!media.detectionReason.empty())
                message += L", rule=" + media.detectionReason;
            message += L", sessions=" + std::to_wstring(m_controller.Sessions().size());
            if (decision.mode == MergeMode::NoMedia)
                message += L", bridge=" + BuildBridgeStateSummary(Hints());
            m_log(L"INFO", L"media", message);
        }

        m_lastMedia = media;
        m_presence->UpdateMedia(media);
        m_lastPushAt = std::chrono::steady_clock::now();
        m_lastPushPlaying = !media.title.empty() && media.isPlaying;

        if (m_mediaChanged)
            m_mediaChanged(m_lastMedia);
    }
}
