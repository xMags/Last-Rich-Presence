#pragma once
#include "pch.h"
#include "media/MediaInfo.h"
#include "media/MediaSessionArbiter.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

namespace GSMTC = winrt::Windows::Media::Control;

// Watches every Windows media session (GSMTC), not just the one Windows considers
// current, and reports the full list whenever any session changes. Choosing what to
// show is left to lrp::media::DecideMedia.
//
// Threading: WinRT raises session events on thread-pool threads; the callback is
// invoked on those threads with no internal lock held and must marshal to the UI
// thread itself. Start/Stop may be called from any thread. Results that arrive after
// Stop() (or from a superseded request) are discarded.
class MediaDetector : public std::enable_shared_from_this<MediaDetector>
{
public:
    using SessionsChangedCallback = std::function<void(lrp::media::MediaSessionUpdate)>;

    MediaDetector() = default;
    ~MediaDetector();

    MediaDetector(const MediaDetector&) = delete;
    MediaDetector& operator=(const MediaDetector&) = delete;

    void Start();
    void Stop();
    void SetCallback(SessionsChangedCallback callback);

private:
    struct TrackedSession
    {
        uint64_t id{ 0 };
        GSMTC::GlobalSystemMediaTransportControlsSession session{ nullptr };
        std::wstring appUserModelId;
        winrt::event_token mediaPropertiesToken{};
        winrt::event_token playbackToken{};
        winrt::event_token timelineToken{};
        uint64_t latestRequestId{ 0 };
        bool hasInfo{ false };
        MediaInfo info;
        uint64_t lastChangeOrder{ 0 };
    };

    void InitializeAsync(uint64_t generation);
    void SyncSessions(uint64_t generation);
    void RefreshCurrentSession(uint64_t generation);
    void RefreshSession(uint64_t sessionId, uint64_t generation);
    void ApplySessionInfo(uint64_t sessionId, uint64_t requestId, uint64_t generation, MediaInfo info);
    void Publish(uint64_t generation);
    void InvokeCallback(lrp::media::MediaSessionUpdate update);

    // Requires m_mutex.
    void SubscribeLocked(TrackedSession& tracked, uint64_t generation);
    static void UnsubscribeLocked(TrackedSession& tracked);

    static MediaInfo ReadSessionInfo(
        GSMTC::GlobalSystemMediaTransportControlsSession const& session,
        GSMTC::GlobalSystemMediaTransportControlsSessionMediaProperties const& properties);

    mutable std::mutex m_mutex;
    GSMTC::GlobalSystemMediaTransportControlsSessionManager m_sessionManager{ nullptr };
    winrt::event_token m_sessionsChangedToken{};
    winrt::event_token m_currentSessionChangedToken{};
    GSMTC::GlobalSystemMediaTransportControlsSession m_currentSession{ nullptr };
    std::wstring m_currentAppUserModelId;
    std::vector<TrackedSession> m_tracked;
    uint64_t m_nextSessionId{ 0 };
    uint64_t m_changeCounter{ 0 };
    uint64_t m_publishSequence{ 0 };

    mutable std::mutex m_callbackMutex;
    SessionsChangedCallback m_callback;

    std::atomic<bool> m_running{ false };
    std::atomic<uint64_t> m_generation{ 0 };
};
