#include "pch.h"
#include "ShellNavigator.h"

#include "MotionTokens.h"

namespace
{
    using winrt::Microsoft::UI::Xaml::FrameworkElement;
    using winrt::Microsoft::UI::Xaml::Visibility;
    using winrt::Microsoft::UI::Xaml::Controls::NavigationViewItem;
    using winrt::Microsoft::UI::Xaml::Media::TranslateTransform;
    using winrt::Microsoft::UI::Xaml::Media::Animation::DoubleAnimation;
    using winrt::Microsoft::UI::Xaml::Media::Animation::Storyboard;

    TranslateTransform EnsureTranslateTransform(FrameworkElement const& element)
    {
        auto transform = element.RenderTransform().try_as<TranslateTransform>();
        if (!transform)
        {
            transform = TranslateTransform();
            element.RenderTransform(transform);
        }
        return transform;
    }

    DoubleAnimation MakeAnimation(double from, double to, bool easeIn)
    {
        DoubleAnimation animation;
        animation.From(from);
        animation.To(to);
        animation.Duration(lrp::ui::motion::Duration(lrp::ui::motion::kPageTransitionMs));
        if (easeIn)
            animation.EasingFunction(lrp::ui::motion::EaseIn());
        else
            animation.EasingFunction(lrp::ui::motion::EaseOut());
        return animation;
    }

    void ResetHost(FrameworkElement const& host, Visibility visibility)
    {
        if (!host)
            return;

        host.Visibility(visibility);
        host.Opacity(1.0);
        if (auto transform = host.RenderTransform().try_as<TranslateTransform>())
            transform.X(0.0);
    }
}

namespace lrp::ui
{
    ShellNavigator::ShellNavigator(
        winrt::Microsoft::UI::Xaml::Controls::NavigationView navView,
        std::vector<ShellPageRoute> routes,
        std::function<bool()> isMotionEnabled,
        DiagnosticLogger log)
        : m_navView(std::move(navView))
        , m_routes(std::move(routes))
        , m_isMotionEnabled(std::move(isMotionEnabled))
        , m_log(std::move(log))
    {
    }

    void ShellNavigator::Initialize()
    {
        for (const auto& route : m_routes)
        {
            if (route.navItem)
                route.navItem.Tag(winrt::box_value(AppPageTagHString(route.page)));
        }

        m_activePage = AppPage::Home;
        ShowOnly(m_activePage);
        if (auto navItem = NavItem(m_activePage))
            m_navView.SelectedItem(navItem);
    }

    void ShellNavigator::Shutdown()
    {
        if (m_transition)
        {
            try { m_transition.Stop(); } catch (...) {}
            m_transition = nullptr;
        }
        m_transitionInProgress = false;
        m_queuedPage.reset();
    }

    const ShellPageRoute* ShellNavigator::Route(AppPage page) const
    {
        for (const auto& route : m_routes)
        {
            if (route.page == page)
                return &route;
        }
        return nullptr;
    }

    FrameworkElement ShellNavigator::Host(AppPage page) const
    {
        auto route = Route(page);
        return route ? route->host : FrameworkElement{ nullptr };
    }

    NavigationViewItem ShellNavigator::NavItem(AppPage page) const
    {
        auto route = Route(page);
        return route ? route->navItem : NavigationViewItem{ nullptr };
    }

    void ShellNavigator::ShowOnly(AppPage page)
    {
        for (const auto& route : m_routes)
        {
            if (route.host)
                route.host.Visibility(route.page == page ? Visibility::Visible : Visibility::Collapsed);
        }
    }

    void ShellNavigator::OnSelectionChanged(winrt::Microsoft::UI::Xaml::Controls::NavigationViewSelectionChangedEventArgs const& args)
    {
        auto selectedItem = args.SelectedItem().try_as<NavigationViewItem>();
        if (!selectedItem)
            return;

        auto tag = winrt::unbox_value_or<winrt::hstring>(selectedItem.Tag(), L"");
        auto page = TryAppPageFromTag(tag.c_str());
        if (!page)
        {
            auto tagText = std::wstring(tag.c_str());
            if (tagText.empty())
                tagText = L"<empty>";

            m_log(L"WARN", L"navigation", L"Ignored unknown navigation tag: " + tagText);
            if (auto activeNavItem = NavItem(m_activePage))
                m_navView.SelectedItem(activeNavItem);
            return;
        }

        auto incoming = Host(*page);
        if (!incoming)
        {
            if (auto activeNavItem = NavItem(m_activePage))
                m_navView.SelectedItem(activeNavItem);
            return;
        }

        if (m_transitionInProgress)
        {
            if (*page != m_activePage)
                m_queuedPage = *page;
            return;
        }

        if (*page == m_activePage)
            return;

        auto outgoing = Host(m_activePage);
        const bool forward = IsForwardAppPageTransition(m_activePage, *page);
        const bool involvesSettings = (*page == AppPage::Settings || m_activePage == AppPage::Settings);
        const double incomingOffset = involvesSettings ? 10.0 : 16.0;
        const double outgoingOffset = involvesSettings ? 6.0 : 10.0;

        if (m_transition)
        {
            try { m_transition.Stop(); } catch (...) {}
            m_transition = nullptr;
            m_transitionInProgress = false;
            ShowOnly(m_activePage);
        }

        if (auto route = Route(*page); route && route->resetScroll)
            route->resetScroll();

        if (!m_isMotionEnabled() || !outgoing || outgoing == incoming)
        {
            ShowOnly(*page);
            m_activePage = *page;
            m_transitionInProgress = false;
            return;
        }

        auto outgoingTransform = EnsureTranslateTransform(outgoing);
        auto incomingTransform = EnsureTranslateTransform(incoming);

        outgoing.Visibility(Visibility::Visible);
        outgoing.Opacity(1.0);
        outgoingTransform.X(0.0);

        incoming.Visibility(Visibility::Visible);
        incoming.Opacity(0.0);
        incomingTransform.X(forward ? incomingOffset : -incomingOffset);

        auto outFade = MakeAnimation(1.0, 0.0, true);
        auto outShift = MakeAnimation(0.0, forward ? -outgoingOffset : outgoingOffset, true);
        auto inFade = MakeAnimation(0.0, 1.0, false);
        auto inShift = MakeAnimation(forward ? incomingOffset : -incomingOffset, 0.0, false);

        Storyboard storyboard;
        storyboard.Children().Append(outFade);
        storyboard.Children().Append(outShift);
        storyboard.Children().Append(inFade);
        storyboard.Children().Append(inShift);
        Storyboard::SetTarget(outFade, outgoing);
        Storyboard::SetTargetProperty(outFade, L"Opacity");
        Storyboard::SetTarget(outShift, outgoingTransform);
        Storyboard::SetTargetProperty(outShift, L"X");
        Storyboard::SetTarget(inFade, incoming);
        Storyboard::SetTargetProperty(inFade, L"Opacity");
        Storyboard::SetTarget(inShift, incomingTransform);
        Storyboard::SetTargetProperty(inShift, L"X");

        std::weak_ptr<ShellNavigator> weak = weak_from_this();
        const auto outgoingPage = m_activePage;
        const auto incomingPage = *page;
        storyboard.Completed([weak, outgoingPage, incomingPage](auto const&, auto const&)
        {
            if (auto self = weak.lock())
                self->OnTransitionCompleted(outgoingPage, incomingPage);
        });

        m_queuedPage.reset();
        m_transitionInProgress = true;
        m_activePage = *page;
        m_transition = storyboard;
        storyboard.Begin();
    }

    void ShellNavigator::OnTransitionCompleted(AppPage outgoingPage, AppPage incomingPage)
    {
        ResetHost(Host(outgoingPage), Visibility::Collapsed);
        ResetHost(Host(incomingPage), Visibility::Visible);

        m_transition = nullptr;
        m_transitionInProgress = false;

        auto queuedPage = m_queuedPage;
        m_queuedPage.reset();
        if (!queuedPage || *queuedPage == incomingPage)
            return;

        auto queuedItem = NavItem(*queuedPage);
        if (!Host(*queuedPage) || !queuedItem)
            return;

        // Re-select so OnSelectionChanged runs the transition to the queued page. If the
        // queued item is already selected, bounce through the current item first.
        auto selected = m_navView.SelectedItem().try_as<NavigationViewItem>();
        auto selectedTag = selected ? winrt::unbox_value_or<winrt::hstring>(selected.Tag(), L"") : winrt::hstring{};
        if (selectedTag != AppPageTagHString(*queuedPage))
        {
            m_navView.SelectedItem(queuedItem);
            return;
        }

        if (auto currentItem = NavItem(incomingPage))
            m_navView.SelectedItem(currentItem);
        m_navView.SelectedItem(queuedItem);
    }
}
