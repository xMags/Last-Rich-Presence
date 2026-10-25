#include "media/BrowserHintStore.h"

namespace lrp::media
{
    bool BrowserHintStore::IsConnectedLocked(Clock::time_point now) const
    {
        return m_extensionSeen && (now - m_extensionSeenAt) <= kExtensionConnectedWindow;
    }

    BrowserHintStore::AcceptResult BrowserHintStore::Accept(BrowserHintMessage message, Clock::time_point now)
    {
        std::lock_guard lock(m_mutex);

        const bool wasConnected = IsConnectedLocked(now);
        m_extensionSeen = true;
        m_extensionSeenAt = now;

        // A reconnecting extension restarts its sequence counter.
        if (!wasConnected)
            m_lastAcceptedSequence = -1;

        if (message.isClear)
        {
            m_hasHint = false;
            m_hint = {};
            m_lastAcceptedSequence = -1;
            return AcceptResult::Updated;
        }

        auto& hint = message.hint;
        hint.updatedAt = now;

        // Sequence comes from browser content scripts and can reset when a tab or
        // script reloads. Treat an equal or lower sequence as stale only when the
        // content is unchanged; otherwise accept it so we never get stuck on an old hint.
        if (hint.sequence > 0 && hint.sequence <= m_lastAcceptedSequence &&
            m_hasHint && IsSameHintSnapshot(m_hint, hint))
        {
            m_hint.updatedAt = now;
            return AcceptResult::Refreshed;
        }

        m_hint = std::move(hint);
        m_hasHint = true;
        if (m_hint.sequence > 0)
            m_lastAcceptedSequence = m_hint.sequence;

        return AcceptResult::Updated;
    }

    BrowserHintSnapshot BrowserHintStore::Snapshot(Clock::time_point now) const
    {
        std::lock_guard lock(m_mutex);

        BrowserHintSnapshot snapshot{};
        snapshot.extensionSeen = m_extensionSeen;
        snapshot.extensionConnected = IsConnectedLocked(now);
        snapshot.lastAcceptedSequence = m_lastAcceptedSequence;

        if (m_hasHint)
        {
            snapshot.hintAge = now - m_hint.updatedAt;
            if (snapshot.hintAge < Clock::duration::zero())
                snapshot.hintAge = Clock::duration::zero();

            // Stale hints are reported as absent so no consumer can act on them.
            if (snapshot.hintAge <= kHintFreshWindow)
            {
                snapshot.hasFreshHint = true;
                snapshot.hint = m_hint;
            }
        }

        return snapshot;
    }

    void BrowserHintStore::Reset()
    {
        std::lock_guard lock(m_mutex);
        m_extensionSeen = false;
        m_extensionSeenAt = {};
        m_hasHint = false;
        m_lastAcceptedSequence = -1;
        m_hint = {};
    }
}
