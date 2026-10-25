#pragma once

#include "AppEnums.h"

#include <winrt/Microsoft.UI.Windowing.h>
#include <winrt/Microsoft.UI.Xaml.h>

#include <cstdint>
#include <filesystem>

namespace lrp::ui
{
    // Sizes the window, sets its icon, extends content into the title bar, and keeps the
    // restored size fixed (maximize and full screen still work).
    void ConfigureFixedSizeWindow(
        winrt::Microsoft::UI::Windowing::AppWindow const& appWindow,
        int32_t width,
        int32_t height,
        const std::filesystem::path& iconPath);

    // Applies the app theme to the content root and matches the caption buttons to it.
    void ApplyWindowTheme(
        winrt::Microsoft::UI::Windowing::AppWindow const& appWindow,
        winrt::Microsoft::UI::Xaml::FrameworkElement const& root,
        AppThemeMode themeMode);
}
