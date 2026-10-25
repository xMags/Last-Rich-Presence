#pragma once

#include "AppCallbacks.h"
#include "AppPage.h"

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Media.Animation.h>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace lrp::ui
{
    struct ShellPageRoute
    {
        AppPage page{ AppPage::Home };
        winrt::Microsoft::UI::Xaml::FrameworkElement host{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::NavigationViewItem navItem{ nullptr };
        std::function<void()> resetScroll;
    };

    // Switches between the shell's pages in response to NavigationView selection, with a
    // short slide/fade transition when motion is enabled. Selections made mid-transition
    // are queued and applied when it completes.
    //
    // Threading: UI thread only. Held by shared_ptr so storyboard callbacks can use a weak
    // reference and never outlive it.
    class ShellNavigator : public std::enable_shared_from_this<ShellNavigator>
    {
    public:
        ShellNavigator(
            winrt::Microsoft::UI::Xaml::Controls::NavigationView navView,
            std::vector<ShellPageRoute> routes,
            std::function<bool()> isMotionEnabled,
            DiagnosticLogger log);

        // Tags nav items and shows the Home page.
        void Initialize();
        void OnSelectionChanged(winrt::Microsoft::UI::Xaml::Controls::NavigationViewSelectionChangedEventArgs const& args);
        void Shutdown();

    private:
        [[nodiscard]] const ShellPageRoute* Route(AppPage page) const;
        [[nodiscard]] winrt::Microsoft::UI::Xaml::FrameworkElement Host(AppPage page) const;
        [[nodiscard]] winrt::Microsoft::UI::Xaml::Controls::NavigationViewItem NavItem(AppPage page) const;
        void ShowOnly(AppPage page);
        void OnTransitionCompleted(AppPage outgoingPage, AppPage incomingPage);

        winrt::Microsoft::UI::Xaml::Controls::NavigationView m_navView{ nullptr };
        std::vector<ShellPageRoute> m_routes;
        std::function<bool()> m_isMotionEnabled;
        DiagnosticLogger m_log;
        AppPage m_activePage{ AppPage::Home };
        std::optional<AppPage> m_queuedPage;
        bool m_transitionInProgress{ false };
        winrt::Microsoft::UI::Xaml::Media::Animation::Storyboard m_transition{ nullptr };
    };
}
