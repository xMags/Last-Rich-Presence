#pragma once

#include "AppCallbacks.h"

#include <cstdint>
#include <functional>
#include <memory>

namespace lrp::settings
{
    // Applies "launch on startup" through whichever mechanism this install supports:
    // the packaged StartupTask when the app has package identity, otherwise the per-user
    // Run registry key (also used as a fallback when the StartupTask is refused).
    //
    // Threading: call Apply() on the UI thread. The result callback runs on the UI thread
    // after the asynchronous StartupTask calls complete. Results of superseded requests are
    // dropped, so only the latest request reports back.
    class LaunchOnStartupCoordinator : public std::enable_shared_from_this<LaunchOnStartupCoordinator>
    {
    public:
        struct Result
        {
            bool applied{ false };   // launch on startup is actually configured now
            bool userInitiated{ false };
            bool persist{ false };
        };

        explicit LaunchOnStartupCoordinator(DiagnosticLogger log);

        void SetResultCallback(std::function<void(const Result&)> callback);
        void Apply(bool enabled, bool startMinimizedToTray, bool userInitiated, bool persist);

    private:
        static void ApplyAsync(
            std::weak_ptr<LaunchOnStartupCoordinator> weak,
            bool enabled,
            bool startMinimizedToTray,
            bool userInitiated,
            bool persist,
            uint64_t requestVersion);

        DiagnosticLogger m_log;
        std::function<void(const Result&)> m_resultCallback;
        uint64_t m_requestVersion{ 0 };
    };
}
