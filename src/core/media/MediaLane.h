#pragma once

#include "AppCallbacks.h"
#include "DiscordRPC.h"
#include "MediaDetector.h"
#include "PresenceManager.h"
#include "SettingsModels.h"
#include "media/BrowserHintPipeServer.h"
#include "media/BrowserHintStore.h"
#include "media/MediaLaneController.h"

#include <chrono>
#include <functional>
#include <memory>
#include <string>

namespace lrp::media
{
    // Media lane runtime: Windows media sessions and browser hints in, one Discord
    // activity out. Owns the session detector, the browser-hint bridge, the decision
    // logic, and the media Discord connection.
    //
    // Threading: UI thread only. Detector and pipe callbacks are marshalled through the
    // UiPoster before touching lane state.
    class MediaLane
    {
    public:
        using MediaChangedCallback = std::function<void(const MediaInfo&)>;

        MediaLane(UiPoster post, DiagnosticLogger log);
        ~MediaLane();

        MediaLane(const MediaLane&) = delete;
        MediaLane& operator=(const MediaLane&) = delete;

        // Raised with the media now published (empty when nothing is shown).
        void SetMediaChangedCallback(MediaChangedCallback callback);
        // Raised when a new desktop app was discovered and the allowlist must be saved.
        void SetPreferencesChangedCallback(MediaLaneController::PreferencesChangedCallback callback);

        void ApplySettings(const settings::MediaSettings& settings);

        // First start: detector, Discord connection, and browser bridge.
        void Start(bool richPresenceEnabled);
        // Follows the global Rich Presence switch.
        void SetRichPresenceEnabled(bool enabled);
        // Re-decides with current sessions, hints, and settings.
        void Reevaluate();
        // Re-sends the current activity after display-only settings changed.
        void RefreshPresence();
        void Shutdown();

        [[nodiscard]] const MediaInfo& LastMedia() const noexcept { return m_lastMedia; }
        [[nodiscard]] const std::wstring& MergeState() const noexcept { return m_mergeState; }
        [[nodiscard]] const MediaDecision& LastDecision() const noexcept { return m_controller.LastDecision(); }
        [[nodiscard]] size_t SessionCount() const noexcept { return m_controller.Sessions().size(); }
        [[nodiscard]] bool IsDiscordConnected() const;
        [[nodiscard]] DiscordRpcStatus TransportStatus() const;
        [[nodiscard]] BrowserHintSnapshot Hints() const;
        [[nodiscard]] BrowserHintPipeServer::Status BridgeStatus() const;
        // Playing now, or was playing within the last few seconds (avoids flicker).
        [[nodiscard]] bool IsLive() const;
        [[nodiscard]] bool TryGetLiveTimeline(const MediaInfo& media, int& positionOut, int& durationOut) const;

    private:
        void OnDecision(const MediaDecision& decision);

        UiPoster m_post;
        DiagnosticLogger m_log;
        MediaChangedCallback m_mediaChanged;
        // Declaration order matters: the pipe server writes into the hint store and the
        // controller reads it, so the store is constructed first and destroyed last.
        BrowserHintStore m_hintStore;
        BrowserHintPipeServer m_pipeServer;
        MediaLaneController m_controller{ m_hintStore };
        std::shared_ptr<MediaDetector> m_detector;
        std::shared_ptr<PresenceManager> m_presence;
        bool m_enabled{ false };
        bool m_shutdown{ false };
        MediaInfo m_lastMedia{};
        std::wstring m_mergeState;
        std::wstring m_lastLogKey;
        std::chrono::steady_clock::time_point m_lastPushAt{};
        bool m_lastPushPlaying{ false };
    };
}
