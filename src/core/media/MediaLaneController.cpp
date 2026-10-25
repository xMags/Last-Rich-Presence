#include "media/MediaLaneController.h"

namespace lrp::media
{
    MediaLaneController::MediaLaneController(const BrowserHintStore& hints, ClockSource clock)
        : m_hints(hints)
        , m_clock(clock ? std::move(clock) : ClockSource(&MergeClock::Now))
    {
    }

    void MediaLaneController::SetDecisionCallback(DecisionCallback callback)
    {
        m_decisionCallback = std::move(callback);
    }

    void MediaLaneController::SetPreferencesChangedCallback(PreferencesChangedCallback callback)
    {
        m_preferencesChangedCallback = std::move(callback);
    }

    void MediaLaneController::SetPreferences(MediaSourcePreferences preferences)
    {
        SanitizeMediaSourcePreferences(preferences);
        m_preferences = std::move(preferences);
    }

    void MediaLaneController::SetPrivacyOptions(PrivacyFilterOptions options)
    {
        m_privacy = std::move(options);
    }

    void MediaLaneController::UpdateSessions(MediaSessionUpdate update)
    {
        if (update.sequence <= m_lastSessionSequence)
            return;

        m_lastSessionSequence = update.sequence;
        m_sessions = std::move(update.sessions);

        const auto clock = m_clock();
        if (RecordDiscoveredSessions(clock) && m_preferencesChangedCallback)
            m_preferencesChangedCallback(m_preferences);

        Reevaluate();
    }

    void MediaLaneController::Reevaluate()
    {
        const auto clock = m_clock();
        const auto hints = m_hints.Snapshot(clock.steadyNow);
        m_lastDecision = DecideMedia({ m_sessions, m_preferences, hints, m_privacy, clock });

        if (m_decisionCallback)
            m_decisionCallback(m_lastDecision);
    }

    void MediaLaneController::Reset()
    {
        m_sessions.clear();
        m_lastDecision = {};
    }

    bool MediaLaneController::RecordDiscoveredSessions(const MergeClock& clock)
    {
        const auto nowUnixSeconds = std::chrono::duration_cast<std::chrono::seconds>(
            clock.systemNow.time_since_epoch()).count();

        bool changed = false;
        for (const auto& session : m_sessions)
        {
            // Only apps that actually played something are worth listing, and messaging
            // apps are skipped because enabling them could never show anything.
            if (session.info.browserSession || session.info.title.empty() || IsBlockedMessengerMedia(session.info))
                continue;

            const auto identity = IdentifyMediaSource(session.info.sourceName);
            changed = RecordDiscoveredSource(m_preferences, identity, nowUnixSeconds) || changed;
        }
        return changed;
    }
}
