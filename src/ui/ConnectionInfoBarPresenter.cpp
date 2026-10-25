#include "pch.h"
#include "ConnectionInfoBarPresenter.h"

#include "MotionTokens.h"

namespace
{
    constexpr auto kBannerVisibleFor = std::chrono::seconds(4);
}

namespace lrp::ui
{
    ConnectionInfoBarPresenter::ConnectionInfoBarPresenter(
        winrt::Microsoft::UI::Xaml::Controls::InfoBar infoBar,
        std::function<bool()> isMotionEnabled,
        DiagnosticLogger log)
        : m_infoBar(std::move(infoBar))
        , m_isMotionEnabled(std::move(isMotionEnabled))
        , m_log(std::move(log))
    {
    }

    void ConnectionInfoBarPresenter::Update(bool connected)
    {
        if (m_shutdown || connected == m_wasConnected)
            return;

        m_wasConnected = connected;
        Show(connected);
    }

    void ConnectionInfoBarPresenter::Shutdown()
    {
        m_shutdown = true;

        if (m_hideTimer)
        {
            m_hideTimer.Stop();
            m_hideTimer = nullptr;
        }

        if (m_fade)
        {
            try { m_fade.Stop(); } catch (...) {}
            m_fade = nullptr;
        }
    }

    void ConnectionInfoBarPresenter::Show(bool connected)
    {
        if (m_fade)
        {
            try { m_fade.Stop(); } catch (...) {}
            m_fade = nullptr;
        }

        m_infoBar.Opacity(1.0);

        if (connected)
        {
            m_infoBar.Severity(winrt::Microsoft::UI::Xaml::Controls::InfoBarSeverity::Success);
            m_infoBar.Title(L"Connected");
            m_infoBar.Message(L"Discord Rich Presence is now active.");
            m_log(L"INFO", L"discord", L"Connected");
        }
        else
        {
            m_infoBar.Severity(winrt::Microsoft::UI::Xaml::Controls::InfoBarSeverity::Warning);
            m_infoBar.Title(L"Disconnected");
            m_infoBar.Message(L"Lost connection to Discord. Reconnecting...");
            m_log(L"WARN", L"discord", L"Disconnected, reconnecting");
        }

        m_infoBar.IsOpen(true);
        ++m_version;

        if (!m_hideTimer)
        {
            m_hideTimer = winrt::Microsoft::UI::Xaml::DispatcherTimer();
            std::weak_ptr<ConnectionInfoBarPresenter> weak = weak_from_this();
            m_hideTimer.Tick([weak](auto const&, auto const&)
            {
                if (auto self = weak.lock())
                    self->OnHideTimerTick();
            });
        }

        m_hideTimer.Interval(kBannerVisibleFor);
        m_hideTimer.Start();
    }

    void ConnectionInfoBarPresenter::OnHideTimerTick()
    {
        if (m_hideTimer)
            m_hideTimer.Stop();

        if (m_shutdown || !m_infoBar.IsOpen())
            return;

        if (!m_isMotionEnabled())
        {
            m_infoBar.IsOpen(false);
            m_infoBar.Opacity(1.0);
            return;
        }

        winrt::Microsoft::UI::Xaml::Media::Animation::DoubleAnimation fade;
        fade.From(1.0);
        fade.To(0.0);
        fade.Duration(motion::Duration(motion::kInfoBarFadeMs));
        fade.EasingFunction(motion::EaseIn());

        winrt::Microsoft::UI::Xaml::Media::Animation::Storyboard storyboard;
        storyboard.Children().Append(fade);
        winrt::Microsoft::UI::Xaml::Media::Animation::Storyboard::SetTarget(fade, m_infoBar);
        winrt::Microsoft::UI::Xaml::Media::Animation::Storyboard::SetTargetProperty(fade, L"Opacity");

        std::weak_ptr<ConnectionInfoBarPresenter> weak = weak_from_this();
        const auto version = m_version;
        storyboard.Completed([weak, version](auto const&, auto const&)
        {
            auto self = weak.lock();
            // A newer banner was shown while this one faded; leave it open.
            if (!self || version != self->m_version)
                return;

            self->m_infoBar.IsOpen(false);
            self->m_infoBar.Opacity(1.0);
            self->m_fade = nullptr;
        });

        m_fade = storyboard;
        storyboard.Begin();
    }
}
