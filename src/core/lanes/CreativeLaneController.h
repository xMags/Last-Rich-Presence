#pragma once

#include "ActivityLaneCoordinator.h"
#include "AppCallbacks.h"
#include "CreativeDetector.h"
#include "CreativePresenceManager.h"
#include "SettingsModels.h"

#include <chrono>
#include <functional>
#include <memory>

namespace lrp::lanes
{
    // What the Creativity lane is showing right now, for the UI.
    struct CreativeLaneView
    {
        CreativeActivityInfo raw;           // latest detector snapshot
        bool rawAllowed{ true };            // raw is inactive, or its app is enabled
        CreativeActivityInfo effective;     // what is (or would be) published
        bool hasEffective{ false };
        bool held{ false };                 // effective is the last app, held after it closed
        int heldSecondsLeft{ 0 };
    };

    // Creativity lane: owns the Adobe-family detector and its Discord connection, applies
    // the per-app filter, privacy mode, idle hold, and media priority rules.
    //
    // Threading: UI thread only. Detector callbacks are marshalled through the UiPoster.
    class CreativeLaneController
    {
    public:
        static constexpr int kIdleHoldSeconds = 5;

        CreativeLaneController(UiPoster post, DiagnosticLogger log);
        ~CreativeLaneController();

        CreativeLaneController(const CreativeLaneController&) = delete;
        CreativeLaneController& operator=(const CreativeLaneController&) = delete;

        void SetActivityChangedCallback(std::function<void()> callback);
        // Reports whether media is currently playing, for the media-vs-creativity priority.
        void SetMediaPlayingProvider(std::function<bool()> provider);

        void ApplySettings(const settings::CreativeSettings& settings);
        void SetGlobalEnabled(bool enabled);

        void Start();
        void ApplyRuntimeState();
        // Publishes, holds, or clears the Discord activity; also expires idle holds, so it
        // is called periodically.
        void Sync();
        void Shutdown();

        [[nodiscard]] bool IsAppEnabled(const CreativeActivityInfo& info) const;
        [[nodiscard]] CreativeLaneView View() const;
        [[nodiscard]] const settings::CreativeSettings& Settings() const noexcept { return m_settings; }
        [[nodiscard]] bool IsGlobalEnabled() const noexcept { return m_globalEnabled; }
        [[nodiscard]] const ActivityLaneState& LaneState() const noexcept { return m_laneState; }
        [[nodiscard]] DiscordRpcStatus TransportStatus() const;

    private:
        void OnActivity(const CreativeActivityInfo& info);
        bool TryGetEffectiveActivity(CreativeActivityInfo& infoOut, bool& heldOut) const;
        void ClearHeldActivity();

        UiPoster m_post;
        DiagnosticLogger m_log;
        std::function<void()> m_activityChanged;
        std::function<bool()> m_isMediaPlaying;
        std::shared_ptr<CreativeDetector> m_detector;
        std::shared_ptr<CreativePresenceManager> m_presence;
        settings::CreativeSettings m_settings{};
        bool m_globalEnabled{ true };
        bool m_started{ false };
        bool m_presenceRunning{ false };
        CreativeActivityInfo m_lastActivity{};
        CreativeActivityInfo m_lastAcceptedActivity{};
        std::chrono::steady_clock::time_point m_lastActiveSeenAt{};
        ActivityLaneState m_laneState{};
    };
}
