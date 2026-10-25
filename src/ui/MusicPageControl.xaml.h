#pragma once

#include "MusicPageControl.g.h"

#include "PageModels.h"

#include <functional>
#include <string>
#include <vector>

namespace winrt::Last_Rich_Presence::implementation
{
    struct MusicPageControl : MusicPageControlT<MusicPageControl>
    {
        MusicPageControl();

        void ApplyState(lrp::ui::MusicPageState const& state);
        void ApplySettings(lrp::ui::MusicPageSettings const& settings);
        lrp::ui::MusicPageSettings ReadSettings();
        void SetSettingsChangedCallback(std::function<void(lrp::ui::MusicPageSettings const&)> callback);
        // Raised with a discovered source key when the user removes it from the list.
        void SetForgetSourceCallback(std::function<void(std::wstring const&)> callback);
        void SetAlbumThumbnail(winrt::Microsoft::UI::Xaml::Media::ImageSource const& source);
        void ClearAlbumThumbnail();
        void SetSongProgress(double progressPercent, bool motionEnabled, bool isPlaying, bool hasMedia);
        void SetSongWaveActive(bool active, bool motionEnabled);
        void ResetScrollPosition();

        void OnTimestampToggled(winrt::Windows::Foundation::IInspectable const& sender,
                                winrt::Microsoft::UI::Xaml::RoutedEventArgs const& e);
        void OnSourceToggled(winrt::Windows::Foundation::IInspectable const& sender,
                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const& e);
        void OnSourceDebugToggled(winrt::Windows::Foundation::IInspectable const& sender,
                                  winrt::Microsoft::UI::Xaml::RoutedEventArgs const& e);
        void OnPausedToggled(winrt::Windows::Foundation::IInspectable const& sender,
                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const& e);
        void OnAlbumArtToggled(winrt::Windows::Foundation::IInspectable const& sender,
                               winrt::Microsoft::UI::Xaml::RoutedEventArgs const& e);
        void OnSelectAllSourcesClicked(winrt::Windows::Foundation::IInspectable const& sender,
                                       winrt::Microsoft::UI::Xaml::RoutedEventArgs const& e);
        void OnDeselectAllSourcesClicked(winrt::Windows::Foundation::IInspectable const& sender,
                                         winrt::Microsoft::UI::Xaml::RoutedEventArgs const& e);

    private:
        // A generated checkbox and the row it was built from.
        struct SourceRow
        {
            lrp::ui::MediaSourceToggle model;
            winrt::Microsoft::UI::Xaml::Controls::CheckBox check{ nullptr };
        };

        void UpdateSongWaveClip(double progressPercent);
        void RaiseSettingsChanged();
        void ApplySourceRows(std::vector<lrp::ui::MediaSourceToggle> const& catalog,
                             std::vector<lrp::ui::MediaSourceToggle> const& discovered);
        void RebuildCatalogSources(std::vector<lrp::ui::MediaSourceToggle> const& toggles);
        void RebuildDiscoveredSources(std::vector<lrp::ui::MediaSourceToggle> const& toggles);
        void SetAllCatalogChecks(bool value);
        winrt::Microsoft::UI::Xaml::Controls::CheckBox CreateSourceCheckBox(lrp::ui::MediaSourceToggle const& toggle);

        std::function<void(lrp::ui::MusicPageSettings const&)> m_settingsChangedCallback;
        std::function<void(std::wstring const&)> m_forgetSourceCallback;
        std::vector<SourceRow> m_catalogRows;
        std::vector<SourceRow> m_discoveredRows;
        bool m_blockSettingsCallback{ false };
        winrt::Microsoft::UI::Xaml::Media::Animation::Storyboard m_songProgressStoryboard{ nullptr };
        winrt::Microsoft::UI::Xaml::Media::Animation::Storyboard m_songWaveStoryboard{ nullptr };
        double m_songProgressTarget{ 0.0 };
    };
}

namespace winrt::Last_Rich_Presence::factory_implementation
{
    struct MusicPageControl : MusicPageControlT<MusicPageControl, implementation::MusicPageControl>
    {
    };
}
