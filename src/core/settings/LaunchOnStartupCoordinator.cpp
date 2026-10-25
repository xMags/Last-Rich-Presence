#include "pch.h"
#include "settings/LaunchOnStartupCoordinator.h"

#include "StartupRegistration.h"

namespace
{
    constexpr wchar_t kStartupTaskId[] = L"LastRichPresenceStartupTask";

    winrt::fire_and_forget RunApply(
        std::weak_ptr<lrp::settings::LaunchOnStartupCoordinator> weak,
        lrp::DiagnosticLogger log,
        bool enabled,
        bool startMinimizedToTray,
        bool userInitiated,
        std::function<void(bool applied, bool usedRunRegistryFallback)> complete)
    {
        // The coordinator (and the logger's owner) may be gone after an await.
        auto logIfAlive = [&weak, &log](const wchar_t* level, const wchar_t* message)
        {
            if (weak.lock())
                log(level, L"settings", message);
        };

        bool applied = false;
        bool usedRunRegistryFallback = false;
        bool shouldUseRunRegistryFallback = !lrp::startup::HasPackageIdentity();

        if (!shouldUseRunRegistryFallback)
        {
            try
            {
                auto startupTask = co_await winrt::Windows::ApplicationModel::StartupTask::GetAsync(kStartupTaskId);
                auto state = startupTask.State();

                if (enabled)
                {
                    if (state == winrt::Windows::ApplicationModel::StartupTaskState::Disabled)
                        state = co_await startupTask.RequestEnableAsync();

                    applied =
                        state == winrt::Windows::ApplicationModel::StartupTaskState::Enabled ||
                        state == winrt::Windows::ApplicationModel::StartupTaskState::EnabledByPolicy;

                    if (userInitiated && !applied)
                        logIfAlive(L"WARN", L"Startup enable request was denied by system policy/user setting");
                }
                else
                {
                    startupTask.Disable();
                    applied = false;
                }
            }
            catch (...)
            {
                shouldUseRunRegistryFallback = true;
            }
        }

        if (shouldUseRunRegistryFallback)
        {
            usedRunRegistryFallback = true;
            if (lrp::startup::SetRunStartupEnabledForCurrentExecutable(enabled, startMinimizedToTray))
                applied = enabled ? lrp::startup::IsRunStartupEnabledForCurrentExecutable() : false;
            else
                applied = lrp::startup::IsRunStartupEnabledForCurrentExecutable();

            if (userInitiated && !applied && enabled)
                logIfAlive(L"WARN", L"Failed to enable launch on startup");
        }
        else
        {
            auto runConfigured = lrp::startup::IsRunStartupEnabledForCurrentExecutable();

            if (enabled)
            {
                // A Run-key entry from an Inno install stays valid; keep its start-minimized flag in sync.
                if (runConfigured)
                {
                    usedRunRegistryFallback = true;
                    if (lrp::startup::SetRunStartupEnabledForCurrentExecutable(true, startMinimizedToTray))
                        runConfigured = lrp::startup::IsRunStartupEnabledForCurrentExecutable();
                }

                // StartupTask refused even with package identity: fall back to the Run key.
                if (!applied && !runConfigured)
                {
                    usedRunRegistryFallback = true;
                    if (lrp::startup::SetRunStartupEnabledForCurrentExecutable(true, startMinimizedToTray))
                        runConfigured = lrp::startup::IsRunStartupEnabledForCurrentExecutable();
                }

                applied = applied || runConfigured;

                if (userInitiated && !applied)
                    logIfAlive(L"WARN", L"Failed to enable launch on startup");
            }
            else
            {
                // Remove any Run-key entry too, so two startup sources never coexist.
                if (runConfigured)
                {
                    usedRunRegistryFallback = true;
                    lrp::startup::SetRunStartupEnabledForCurrentExecutable(false, false);
                    runConfigured = lrp::startup::IsRunStartupEnabledForCurrentExecutable();
                }

                applied = applied || runConfigured;
            }
        }

        // The awaits above resume in the caller's (UI) apartment.
        if (weak.lock())
            complete(applied, usedRunRegistryFallback);
    }
}

namespace lrp::settings
{
    LaunchOnStartupCoordinator::LaunchOnStartupCoordinator(DiagnosticLogger log)
        : m_log(std::move(log))
    {
    }

    void LaunchOnStartupCoordinator::SetResultCallback(std::function<void(const Result&)> callback)
    {
        m_resultCallback = std::move(callback);
    }

    void LaunchOnStartupCoordinator::Apply(bool enabled, bool startMinimizedToTray, bool userInitiated, bool persist)
    {
        ApplyAsync(weak_from_this(), enabled, startMinimizedToTray, userInitiated, persist, ++m_requestVersion);
    }

    void LaunchOnStartupCoordinator::ApplyAsync(
        std::weak_ptr<LaunchOnStartupCoordinator> weak,
        bool enabled,
        bool startMinimizedToTray,
        bool userInitiated,
        bool persist,
        uint64_t requestVersion)
    {
        auto self = weak.lock();
        if (!self)
            return;

        RunApply(weak, self->m_log, enabled, startMinimizedToTray, userInitiated,
            [weak, userInitiated, persist, requestVersion](bool applied, bool usedRunRegistryFallback)
            {
                auto strong = weak.lock();
                if (!strong)
                    return;

                // A newer request is in flight; it will report the final state.
                if (requestVersion != strong->m_requestVersion)
                    return;

                if (userInitiated)
                {
                    if (usedRunRegistryFallback)
                        strong->m_log(L"INFO", L"settings", L"Launch on startup configured using registry fallback");
                    strong->m_log(L"INFO", L"settings", applied ? L"Launch on startup enabled" : L"Launch on startup disabled");
                }

                if (strong->m_resultCallback)
                    strong->m_resultCallback({ applied, userInitiated, persist });
            });
    }
}
