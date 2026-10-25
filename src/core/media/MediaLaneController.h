#pragma once

#include "media/BrowserHintStore.h"
#include "media/MediaPrivacyFilter.h"
#include "media/MediaSessionArbiter.h"
#include "media/MediaSourcePolicy.h"

#include <functional>
#include <vector>

namespace lrp::media
{
    // Turns raw Windows media sessions plus browser hints into the one media item
    // (or nothing) that the media lane publishes.
    //
    // Threading: not thread-safe; every member is called on the UI thread. Session
    // lists and hint notifications are marshalled there by the caller. Callbacks are
    // invoked synchronously on that thread.
    class MediaLaneController
    {
    public:
        using DecisionCallback = std::function<void(const MediaDecision&)>;
        using PreferencesChangedCallback = std::function<void(const MediaSourcePreferences&)>;
        using ClockSource = std::function<MergeClock()>;

        explicit MediaLaneController(const BrowserHintStore& hints, ClockSource clock = &MergeClock::Now);

        void SetDecisionCallback(DecisionCallback callback);
        // Raised when a new desktop app is discovered so the caller can persist it.
        void SetPreferencesChangedCallback(PreferencesChangedCallback callback);

        void SetPreferences(MediaSourcePreferences preferences);
        void SetPrivacyOptions(PrivacyFilterOptions options);

        // Ignored when the update is not newer than the last one applied.
        void UpdateSessions(MediaSessionUpdate update);
        // Re-runs the decision with the current sessions, hints, and settings.
        void Reevaluate();
        // Forgets sessions and the last decision (used when Rich Presence is disabled).
        void Reset();

        [[nodiscard]] const MediaDecision& LastDecision() const noexcept { return m_lastDecision; }
        [[nodiscard]] const MediaSourcePreferences& Preferences() const noexcept { return m_preferences; }
        [[nodiscard]] const std::vector<MediaSessionSnapshot>& Sessions() const noexcept { return m_sessions; }

    private:
        bool RecordDiscoveredSessions(const MergeClock& clock);

        const BrowserHintStore& m_hints;
        ClockSource m_clock;
        DecisionCallback m_decisionCallback;
        PreferencesChangedCallback m_preferencesChangedCallback;
        MediaSourcePreferences m_preferences;
        PrivacyFilterOptions m_privacy;
        std::vector<MediaSessionSnapshot> m_sessions;
        // Monotonic across Reset(): an update queued before a reset must stay stale.
        uint64_t m_lastSessionSequence{ 0 };
        MediaDecision m_lastDecision;
    };
}
