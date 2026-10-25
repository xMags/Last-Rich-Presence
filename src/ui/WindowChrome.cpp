#include "pch.h"
#include "WindowChrome.h"

namespace
{
    using winrt::Microsoft::UI::ColorHelper;
    using winrt::Microsoft::UI::Windowing::AppWindow;
    using winrt::Microsoft::UI::Windowing::AppWindowChangedEventArgs;
    using winrt::Microsoft::UI::Windowing::AppWindowPresenterKind;
    using winrt::Microsoft::UI::Windowing::OverlappedPresenter;
    using winrt::Microsoft::UI::Windowing::OverlappedPresenterState;
    using winrt::Microsoft::UI::Xaml::ElementTheme;
}

namespace lrp::ui
{
    void ConfigureFixedSizeWindow(AppWindow const& appWindow, int32_t width, int32_t height, const std::filesystem::path& iconPath)
    {
        if (!appWindow)
            return;

        appWindow.Resize({ width, height });

        try
        {
            if (std::filesystem::exists(iconPath))
                appWindow.SetIcon(iconPath.wstring());
        }
        catch (...) {}

        if (auto presenter = appWindow.Presenter().try_as<OverlappedPresenter>())
        {
            presenter.IsResizable(false);
            presenter.IsMinimizable(true);
            presenter.IsMaximizable(true);
        }

        appWindow.Changed([width, height](AppWindow const& sender, AppWindowChangedEventArgs const& args)
        {
            if (!args.DidSizeChange() && !args.DidPresenterChange())
                return;

            bool allowCurrentSize = false;
            if (auto presenter = sender.Presenter())
            {
                if (presenter.Kind() != AppWindowPresenterKind::Overlapped)
                {
                    allowCurrentSize = true;
                }
                else if (auto overlapped = presenter.try_as<OverlappedPresenter>())
                {
                    allowCurrentSize =
                        overlapped.State() == OverlappedPresenterState::Maximized ||
                        overlapped.State() == OverlappedPresenterState::Minimized;
                }
            }

            if (allowCurrentSize)
                return;

            auto currentSize = sender.Size();
            if (currentSize.Width != width || currentSize.Height != height)
                sender.Resize({ width, height });
        });

        if (auto titleBar = appWindow.TitleBar())
        {
            titleBar.ExtendsContentIntoTitleBar(true);
            titleBar.ButtonBackgroundColor(winrt::Windows::UI::Colors::Transparent());
            titleBar.ButtonInactiveBackgroundColor(winrt::Windows::UI::Colors::Transparent());
        }
    }

    void ApplyWindowTheme(AppWindow const& appWindow, winrt::Microsoft::UI::Xaml::FrameworkElement const& root, AppThemeMode themeMode)
    {
        if (!root)
            return;

        switch (themeMode)
        {
        case AppThemeMode::Light:
            root.RequestedTheme(ElementTheme::Light);
            break;
        case AppThemeMode::Dark:
            root.RequestedTheme(ElementTheme::Dark);
            break;
        default:
            root.RequestedTheme(ElementTheme::Default);
            break;
        }

        if (!appWindow)
            return;

        auto titleBar = appWindow.TitleBar();
        if (!titleBar)
            return;

        bool useDarkGlyphs = false;
        if (themeMode == AppThemeMode::Light)
            useDarkGlyphs = true;
        else if (themeMode == AppThemeMode::FollowSystem)
            useDarkGlyphs = (root.ActualTheme() == ElementTheme::Light);

        const auto foreground = useDarkGlyphs
            ? ColorHelper::FromArgb(0xFF, 0x16, 0x16, 0x16)
            : ColorHelper::FromArgb(0xFF, 0xF2, 0xF2, 0xF2);
        const auto inactiveForeground = useDarkGlyphs
            ? ColorHelper::FromArgb(0x99, 0x16, 0x16, 0x16)
            : ColorHelper::FromArgb(0x99, 0xF2, 0xF2, 0xF2);
        const auto hoverBackground = useDarkGlyphs
            ? ColorHelper::FromArgb(0x14, 0x00, 0x00, 0x00)
            : ColorHelper::FromArgb(0x22, 0xFF, 0xFF, 0xFF);
        const auto pressedBackground = useDarkGlyphs
            ? ColorHelper::FromArgb(0x22, 0x00, 0x00, 0x00)
            : ColorHelper::FromArgb(0x33, 0xFF, 0xFF, 0xFF);

        titleBar.ButtonBackgroundColor(winrt::Windows::UI::Colors::Transparent());
        titleBar.ButtonInactiveBackgroundColor(winrt::Windows::UI::Colors::Transparent());
        titleBar.ButtonForegroundColor(foreground);
        titleBar.ButtonHoverForegroundColor(foreground);
        titleBar.ButtonPressedForegroundColor(foreground);
        titleBar.ButtonInactiveForegroundColor(inactiveForeground);
        titleBar.ButtonHoverBackgroundColor(hoverBackground);
        titleBar.ButtonPressedBackgroundColor(pressedBackground);
    }
}
