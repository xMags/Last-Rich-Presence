#pragma once

#include <winrt/Microsoft.UI.Xaml.Media.Animation.h>
#include <winrt/Microsoft.UI.Xaml.h>

#include <chrono>

// Shared animation timings and easing for shell-level transitions.
namespace lrp::ui::motion
{
    inline constexpr int kFastMs = 140;
    inline constexpr int kStandardMs = 220;
    inline constexpr int kPageTransitionMs = 170;
    inline constexpr int kInfoBarFadeMs = 260;

    inline winrt::Microsoft::UI::Xaml::Duration Duration(int milliseconds)
    {
        return winrt::Microsoft::UI::Xaml::DurationHelper::FromTimeSpan(std::chrono::milliseconds(milliseconds));
    }

    inline winrt::Microsoft::UI::Xaml::Media::Animation::CubicEase EaseOut()
    {
        winrt::Microsoft::UI::Xaml::Media::Animation::CubicEase ease;
        ease.EasingMode(winrt::Microsoft::UI::Xaml::Media::Animation::EasingMode::EaseOut);
        return ease;
    }

    inline winrt::Microsoft::UI::Xaml::Media::Animation::CubicEase EaseIn()
    {
        winrt::Microsoft::UI::Xaml::Media::Animation::CubicEase ease;
        ease.EasingMode(winrt::Microsoft::UI::Xaml::Media::Animation::EasingMode::EaseIn);
        return ease;
    }
}
