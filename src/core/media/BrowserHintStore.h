#pragma once

#include "media/BrowserHint.h"

#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>

namespace lrp::media
{
    // Read-only view of the store at one instant.
    struct BrowserHintSnapshot
    {
        bool extensionSeen{ false };
        // The extension has sent anything (hint, clear, or keep-alive) recently.
        bool extensionConnected{ false };
        // A hint is stored and young enough to describe current playback.
        bool hasFreshHint{ false };
        BrowserHint hint{};
        std::chrono::steady_clock::duration hintAge{};
        int64_t lastAcceptedSequence{ -1 };

        [[nodiscard]] std::optional<BrowserHint> FreshHint() const
        {
            if (!extensionConnected || !hasFreshHint)
                return std::nullopt;
            return hint;
        }
    };

    // Latest hint received from the browser companion extension.
    //
    // Thread safety: every member is safe to call from any thread. The pipe server
    // writes from its worker thread while the UI thread reads snapshots.
    class BrowserHintStore
    {
    public:
        using Clock = std::chrono::steady_clock;

        static constexpr std::chrono::seconds kExtensionConnectedWindow{ 45 };
        static constexpr std::chrono::seconds kHintFreshWindow{ 25 };

        enum class AcceptResult
        {
            // Stored state changed; listeners should re-evaluate media.
            Updated,
            // Same content resent (keep-alive); only timestamps moved.
            Refreshed
        };

        AcceptResult Accept(BrowserHintMessage message, Clock::time_point now);
        [[nodiscard]] BrowserHintSnapshot Snapshot(Clock::time_point now) const;
        void Reset();

    private:
        [[nodiscard]] bool IsConnectedLocked(Clock::time_point now) const;

        mutable std::mutex m_mutex;
        bool m_extensionSeen{ false };
        Clock::time_point m_extensionSeenAt{};
        bool m_hasHint{ false };
        int64_t m_lastAcceptedSequence{ -1 };
        BrowserHint m_hint{};
    };
}
