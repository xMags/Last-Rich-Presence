#pragma once

#include "ActivityLaneCoordinator.h"
#include "AppCallbacks.h"
#include "ProductiveDetector.h"
#include "ProductivePresenceManager.h"
#include "SettingsModels.h"

#include <functional>
#include <memory>

namespace lrp::lanes
{
    // Productivity lane: owns the Office/Codex detector and its Discord connection,
    // decides what to publish from the user's settings, and keeps both in step with the
    // global Rich Presence switch.
    //
    // Threading: UI thread only. Detector callbacks are marshalled through the UiPoster.
    class ProductiveLaneController
    {
    public:
        ProductiveLaneController(UiPoster post, DiagnosticLogger log);
        ~ProductiveLaneController();

        ProductiveLaneController(const ProductiveLaneController&) = delete;
        ProductiveLaneController& operator=(const ProductiveLaneController&) = delete;

        // Raised after a new detector snapshot was stored, before it is published.
        void SetActivityChangedCallback(std::function<void()> callback);

        // Stores settings; call ApplyRuntimeState() to act on them once started.
        void ApplySettings(const settings::ProductiveSettings& settings);
        void SetGlobalEnabled(bool enabled);

        // First start after settings are loaded.
        void Start();
        // Starts/stops the detector and Discord connection to match settings, then publishes.
        void ApplyRuntimeState();
        // Publishes or clears the Discord activity for the latest detector snapshot.
        void Sync();
        void Shutdown();

        [[nodiscard]] bool IsAppEnabled(const ProductiveActivityInfo& info) const;
        [[nodiscard]] const ProductiveActivityInfo& LastActivity() const noexcept { return m_lastActivity; }
        [[nodiscard]] const settings::ProductiveSettings& Settings() const noexcept { return m_settings; }
        [[nodiscard]] bool IsGlobalEnabled() const noexcept { return m_globalEnabled; }
        [[nodiscard]] const ActivityLaneState& LaneState() const noexcept { return m_laneState; }
        [[nodiscard]] DiscordRpcStatus TransportStatus() const;

    private:
        void OnActivity(const ProductiveActivityInfo& info);

        UiPoster m_post;
        DiagnosticLogger m_log;
        std::function<void()> m_activityChanged;
        std::shared_ptr<ProductiveDetector> m_detector;
        std::shared_ptr<ProductivePresenceManager> m_presence;
        settings::ProductiveSettings m_settings{};
        bool m_globalEnabled{ true };
        bool m_started{ false };
        bool m_presenceRunning{ false };
        ProductiveActivityInfo m_lastActivity{};
        ActivityLaneState m_laneState{};
    };
}
