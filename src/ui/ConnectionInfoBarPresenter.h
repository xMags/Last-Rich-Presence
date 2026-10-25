#pragma once

#include "AppCallbacks.h"

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Media.Animation.h>
#include <winrt/Microsoft.UI.Xaml.h>

#include <cstdint>
#include <functional>
#include <memory>

namespace lrp::ui
{
    // Shows a short-lived "Connected" / "Disconnected" banner whenever the Discord
    // connection state flips, then fades it out after a few seconds.
    //
    // Threading: UI thread only. Held by shared_ptr so timer and storyboard callbacks can
    // use a weak reference.
    class ConnectionInfoBarPresenter : public std::enable_shared_from_this<ConnectionInfoBarPresenter>
    {
    public:
        ConnectionInfoBarPresenter(
            winrt::Microsoft::UI::Xaml::Controls::InfoBar infoBar,
            std::function<bool()> isMotionEnabled,
            DiagnosticLogger log);

        void Update(bool connected);
        void Shutdown();

    private:
        void Show(bool connected);
        void OnHideTimerTick();

        winrt::Microsoft::UI::Xaml::Controls::InfoBar m_infoBar{ nullptr };
        std::function<bool()> m_isMotionEnabled;
        DiagnosticLogger m_log;
        winrt::Microsoft::UI::Xaml::DispatcherTimer m_hideTimer{ nullptr };
        winrt::Microsoft::UI::Xaml::Media::Animation::Storyboard m_fade{ nullptr };
        uint64_t m_version{ 0 };
        bool m_wasConnected{ false };
        bool m_shutdown{ false };
    };
}
