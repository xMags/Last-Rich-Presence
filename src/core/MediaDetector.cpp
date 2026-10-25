#include "pch.h"
#include "MediaDetector.h"

#include "TextUtilities.h"
#include "media/MediaSourceCatalog.h"

#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.Control.h>

namespace
{
    using winrt::Windows::Foundation::AsyncStatus;

    void StripSuffixInsensitive(std::wstring& text, const std::wstring& suffix)
    {
        if (text.size() < suffix.size() || suffix.empty())
            return;

        auto tail = text.substr(text.size() - suffix.size());
        if (lrp::ToLowerCopy(tail) == lrp::ToLowerCopy(suffix))
            text.erase(text.size() - suffix.size());
    }

    // Some desktop players append their own name to the session title.
    void NormalizeTitleForService(std::wstring& title, std::wstring_view sourceKey)
    {
        if (sourceKey == L"youtube_music")
        {
            StripSuffixInsensitive(title, L" - YouTube Music");
            StripSuffixInsensitive(title, L" | YouTube Music");
            StripSuffixInsensitive(title, L" - YouTube");
            StripSuffixInsensitive(title, L" | YouTube");
            return;
        }

        if (sourceKey == L"spotify")
        {
            StripSuffixInsensitive(title, L" - Spotify");
            StripSuffixInsensitive(title, L" | Spotify");
            return;
        }

        if (sourceKey == L"apple_music")
        {
            StripSuffixInsensitive(title, L" - Apple Music");
            StripSuffixInsensitive(title, L" | Apple Music");
        }
    }

    bool SameSession(
        GSMTC::GlobalSystemMediaTransportControlsSession const& left,
        GSMTC::GlobalSystemMediaTransportControlsSession const& right) noexcept
    {
        if (!left || !right)
            return false;

        try
        {
            return left == right;
        }
        catch (...)
        {
            return false;
        }
    }

    std::wstring ReadAppUserModelId(GSMTC::GlobalSystemMediaTransportControlsSession const& session) noexcept
    {
        try
        {
            return std::wstring(session.SourceAppUserModelId());
        }
        catch (...)
        {
            return {};
        }
    }
}

MediaDetector::~MediaDetector()
{
    Stop();
}

void MediaDetector::Start()
{
    if (m_running.exchange(true))
        return;

    InitializeAsync(++m_generation);
}

void MediaDetector::Stop()
{
    m_running = false;
    ++m_generation;

    std::lock_guard lock(m_mutex);
    for (auto& tracked : m_tracked)
        UnsubscribeLocked(tracked);
    m_tracked.clear();
    m_currentSession = nullptr;
    m_currentAppUserModelId.clear();

    if (m_sessionManager)
    {
        try { m_sessionManager.SessionsChanged(m_sessionsChangedToken); } catch (...) {}
        try { m_sessionManager.CurrentSessionChanged(m_currentSessionChangedToken); } catch (...) {}
        m_sessionManager = nullptr;
    }
}

void MediaDetector::SetCallback(SessionsChangedCallback callback)
{
    std::lock_guard lock(m_callbackMutex);
    m_callback = std::move(callback);
}

void MediaDetector::InvokeCallback(lrp::media::MediaSessionUpdate update)
{
    SessionsChangedCallback callback;
    {
        std::lock_guard lock(m_callbackMutex);
        callback = m_callback;
    }

    if (callback)
    {
        try { callback(std::move(update)); } catch (...) {}
    }
}

void MediaDetector::InitializeAsync(uint64_t generation)
{
    try
    {
        auto weakSelf = weak_from_this();
        auto managerOp = GSMTC::GlobalSystemMediaTransportControlsSessionManager::RequestAsync();
        managerOp.Completed([weakSelf, generation](auto const& op, AsyncStatus status)
        {
            auto self = weakSelf.lock();
            if (!self || status != AsyncStatus::Completed)
                return;
            if (!self->m_running || generation != self->m_generation.load())
                return;

            {
                std::lock_guard lock(self->m_mutex);
                if (!self->m_running || generation != self->m_generation.load())
                    return;

                try
                {
                    self->m_sessionManager = op.GetResults();
                    if (!self->m_sessionManager)
                        return;

                    self->m_sessionsChangedToken = self->m_sessionManager.SessionsChanged(
                        [weakSelf, generation](auto const&, auto const&)
                        {
                            if (auto strongSelf = weakSelf.lock())
                                strongSelf->SyncSessions(generation);
                        });
                    self->m_currentSessionChangedToken = self->m_sessionManager.CurrentSessionChanged(
                        [weakSelf, generation](auto const&, auto const&)
                        {
                            if (auto strongSelf = weakSelf.lock())
                                strongSelf->RefreshCurrentSession(generation);
                        });
                }
                catch (...)
                {
                    self->m_sessionManager = nullptr;
                    return;
                }
            }

            self->SyncSessions(generation);
        });
    }
    catch (...)
    {
    }
}

void MediaDetector::SyncSessions(uint64_t generation)
{
    std::vector<uint64_t> needsRefresh;

    {
        std::lock_guard lock(m_mutex);
        if (!m_running || generation != m_generation.load() || !m_sessionManager)
            return;

        std::vector<GSMTC::GlobalSystemMediaTransportControlsSession> live;
        try
        {
            for (auto const& session : m_sessionManager.GetSessions())
            {
                if (session)
                    live.push_back(session);
            }
        }
        catch (...)
        {
            return;
        }

        try
        {
            m_currentSession = m_sessionManager.GetCurrentSession();
        }
        catch (...)
        {
            m_currentSession = nullptr;
        }
        m_currentAppUserModelId = m_currentSession ? ReadAppUserModelId(m_currentSession) : std::wstring{};

        std::vector<bool> matched(m_tracked.size(), false);
        std::vector<TrackedSession> next;
        next.reserve(live.size());

        for (auto const& session : live)
        {
            const auto appUserModelId = ReadAppUserModelId(session);

            // Prefer object identity; fall back to the app id so a re-created proxy for
            // the same session keeps its history instead of looking brand new.
            size_t found = m_tracked.size();
            for (size_t index = 0; index < m_tracked.size(); ++index)
            {
                if (!matched[index] && SameSession(m_tracked[index].session, session))
                {
                    found = index;
                    break;
                }
            }
            if (found == m_tracked.size())
            {
                for (size_t index = 0; index < m_tracked.size(); ++index)
                {
                    if (!matched[index] && !appUserModelId.empty() && m_tracked[index].appUserModelId == appUserModelId)
                    {
                        found = index;
                        break;
                    }
                }
            }

            if (found != m_tracked.size())
            {
                matched[found] = true;
                auto tracked = std::move(m_tracked[found]);
                if (!SameSession(tracked.session, session))
                {
                    UnsubscribeLocked(tracked);
                    tracked.session = session;
                    SubscribeLocked(tracked, generation);
                    needsRefresh.push_back(tracked.id);
                }
                next.push_back(std::move(tracked));
                continue;
            }

            TrackedSession tracked;
            tracked.id = ++m_nextSessionId;
            tracked.session = session;
            tracked.appUserModelId = appUserModelId;
            SubscribeLocked(tracked, generation);
            needsRefresh.push_back(tracked.id);
            next.push_back(std::move(tracked));
        }

        for (size_t index = 0; index < m_tracked.size(); ++index)
        {
            if (!matched[index])
                UnsubscribeLocked(m_tracked[index]);
        }

        m_tracked = std::move(next);
    }

    for (auto sessionId : needsRefresh)
        RefreshSession(sessionId, generation);

    // Removals (and current-session changes) are visible immediately; additions are
    // published again once their properties have been read.
    Publish(generation);
}

void MediaDetector::RefreshCurrentSession(uint64_t generation)
{
    {
        std::lock_guard lock(m_mutex);
        if (!m_running || generation != m_generation.load() || !m_sessionManager)
            return;

        try
        {
            m_currentSession = m_sessionManager.GetCurrentSession();
        }
        catch (...)
        {
            m_currentSession = nullptr;
        }
        m_currentAppUserModelId = m_currentSession ? ReadAppUserModelId(m_currentSession) : std::wstring{};
    }

    Publish(generation);
}

void MediaDetector::SubscribeLocked(TrackedSession& tracked, uint64_t generation)
{
    auto weakSelf = weak_from_this();
    const auto sessionId = tracked.id;
    auto onChanged = [weakSelf, sessionId, generation](auto const&, auto const&)
    {
        if (auto self = weakSelf.lock())
            self->RefreshSession(sessionId, generation);
    };

    try
    {
        tracked.mediaPropertiesToken = tracked.session.MediaPropertiesChanged(onChanged);
        tracked.playbackToken = tracked.session.PlaybackInfoChanged(onChanged);
        tracked.timelineToken = tracked.session.TimelinePropertiesChanged(onChanged);
    }
    catch (...)
    {
        // The session died while subscribing; SessionsChanged will remove it.
    }
}

void MediaDetector::UnsubscribeLocked(TrackedSession& tracked)
{
    if (!tracked.session)
        return;

    // Revoking on a session whose source app already exited may throw.
    try { tracked.session.MediaPropertiesChanged(tracked.mediaPropertiesToken); } catch (...) {}
    try { tracked.session.PlaybackInfoChanged(tracked.playbackToken); } catch (...) {}
    try { tracked.session.TimelinePropertiesChanged(tracked.timelineToken); } catch (...) {}
    tracked.mediaPropertiesToken = {};
    tracked.playbackToken = {};
    tracked.timelineToken = {};
}

void MediaDetector::RefreshSession(uint64_t sessionId, uint64_t generation)
{
    GSMTC::GlobalSystemMediaTransportControlsSession session{ nullptr };
    uint64_t requestId = 0;

    {
        std::lock_guard lock(m_mutex);
        if (!m_running || generation != m_generation.load())
            return;

        for (auto& tracked : m_tracked)
        {
            if (tracked.id == sessionId)
            {
                session = tracked.session;
                requestId = ++tracked.latestRequestId;
                break;
            }
        }
    }

    if (!session)
        return;

    // Started without holding m_mutex: Completed may run inline when the operation has
    // already finished, and the handler takes the lock.
    try
    {
        auto weakSelf = weak_from_this();
        auto propertiesOp = session.TryGetMediaPropertiesAsync();
        propertiesOp.Completed([weakSelf, sessionId, requestId, generation, session](auto const& op, AsyncStatus status)
        {
            auto self = weakSelf.lock();
            if (!self || status != AsyncStatus::Completed)
                return;
            if (!self->m_running || generation != self->m_generation.load())
                return;

            MediaInfo info;
            try
            {
                auto properties = op.GetResults();
                if (!properties)
                    return;
                info = ReadSessionInfo(session, properties);
            }
            catch (...)
            {
                return;
            }

            self->ApplySessionInfo(sessionId, requestId, generation, std::move(info));
        });
    }
    catch (...)
    {
    }
}

void MediaDetector::ApplySessionInfo(uint64_t sessionId, uint64_t requestId, uint64_t generation, MediaInfo info)
{
    {
        std::lock_guard lock(m_mutex);
        if (!m_running || generation != m_generation.load())
            return;

        TrackedSession* tracked = nullptr;
        for (auto& candidate : m_tracked)
        {
            if (candidate.id == sessionId)
            {
                tracked = &candidate;
                break;
            }
        }

        // A newer request for this session is in flight (or the session is gone).
        if (!tracked || tracked->latestRequestId != requestId)
            return;

        // Timeline ticks alone do not count as a change for "most recently changed".
        const bool changed =
            !tracked->hasInfo ||
            tracked->info.title != info.title ||
            tracked->info.artist != info.artist ||
            tracked->info.albumTitle != info.albumTitle ||
            tracked->info.isPlaying != info.isPlaying;
        if (changed)
            tracked->lastChangeOrder = ++m_changeCounter;

        tracked->info = std::move(info);
        tracked->hasInfo = true;
    }

    Publish(generation);
}

void MediaDetector::Publish(uint64_t generation)
{
    lrp::media::MediaSessionUpdate update;

    {
        std::lock_guard lock(m_mutex);
        if (!m_running || generation != m_generation.load())
            return;

        update.sequence = ++m_publishSequence;
        update.sessions.reserve(m_tracked.size());
        for (const auto& tracked : m_tracked)
        {
            if (!tracked.hasInfo)
                continue;

            lrp::media::MediaSessionSnapshot snapshot;
            snapshot.info = tracked.info;
            snapshot.isWindowsCurrent =
                SameSession(tracked.session, m_currentSession) ||
                (!m_currentAppUserModelId.empty() && tracked.appUserModelId == m_currentAppUserModelId);
            snapshot.lastChangeOrder = tracked.lastChangeOrder;
            update.sessions.push_back(std::move(snapshot));
        }
    }

    InvokeCallback(std::move(update));
}

MediaInfo MediaDetector::ReadSessionInfo(
    GSMTC::GlobalSystemMediaTransportControlsSession const& session,
    GSMTC::GlobalSystemMediaTransportControlsSessionMediaProperties const& properties)
{
    MediaInfo info;
    info.title = std::wstring(properties.Title());
    info.artist = std::wstring(properties.Artist());
    info.albumTitle = std::wstring(properties.AlbumTitle());
    info.thumbnail = properties.Thumbnail();

    const auto identity = lrp::media::IdentifyMediaSource(ReadAppUserModelId(session));
    info.sourceName = identity.appUserModelId;
    info.sourceKey = identity.sourceKey;
    info.sourceDisplayName = identity.displayName;
    info.browserSession = identity.isBrowser;

    if (identity.isBrowser)
    {
        info.detectionReason = L"browser:" + identity.normalizedAppId;
        info.detectionScore = 10;
    }
    else if (identity.catalogEntry)
    {
        NormalizeTitleForService(info.title, identity.sourceKey);
        info.detectedService = identity.displayName;
        info.detectionReason = L"catalog:" + identity.sourceKey;
        info.detectionScore = 100;
    }
    else
    {
        info.detectedService = identity.displayName;
        info.detectionReason = L"discovered:" + identity.normalizedAppId;
        info.detectionScore = 25;
    }

    // Playback and timeline reads can fail when the source app exits mid-read.
    try
    {
        auto playback = session.GetPlaybackInfo();
        if (playback)
        {
            info.isPlaying = playback.PlaybackStatus() ==
                GSMTC::GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
        }
    }
    catch (...) {}

    try
    {
        auto timeline = session.GetTimelineProperties();
        if (timeline)
        {
            constexpr int64_t kTicksPerSecond = 10'000'000;

            int64_t startTicks = timeline.StartTime().count();
            int64_t positionTicks = timeline.Position().count();
            int64_t endTicks = timeline.EndTime().count();

            if (startTicks < 0) startTicks = 0;
            if (positionTicks < 0) positionTicks = 0;
            if (endTicks < 0) endTicks = 0;

            if (startTicks > 0)
            {
                positionTicks = (positionTicks >= startTicks) ? (positionTicks - startTicks) : 0;
                endTicks = (endTicks >= startTicks) ? (endTicks - startTicks) : 0;
            }

            info.position = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::duration<int64_t, std::ratio<1, kTicksPerSecond>>(positionTicks));
            info.duration = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::duration<int64_t, std::ratio<1, kTicksPerSecond>>(endTicks));

            if (info.duration.count() > 0 && info.position > info.duration)
                info.position = info.duration;

            if (info.isPlaying)
                info.startTime = std::chrono::system_clock::now() - info.position;
        }
    }
    catch (...) {}

    return info;
}
