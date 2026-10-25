#pragma once

#include "PageModels.h"
#include "ProductiveDetector.h"
#include "SettingsModels.h"
#include "lanes/CreativeLaneController.h"
#include "media/BrowserHintPipeServer.h"
#include "media/BrowserHintStore.h"
#include "media/MediaInfo.h"
#include "media/MediaSessionArbiter.h"

#include <string>

// Pure functions that turn app state into the view models each page renders. They read
// nothing but their inputs, so the pages show exactly what the lanes decided.
namespace lrp::ui
{
    [[nodiscard]] std::wstring FormatTime(int totalSeconds);

    struct MusicPageInput
    {
        const MediaInfo& media;
        int positionSeconds{ -1 };   // -1 falls back to the media's own timeline
        int durationSeconds{ -1 };
        bool motionEnabled{ true };
        bool richPresenceEnabled{ true };
        const settings::MediaSettings& settings;
        const media::MediaDecision& decision;
    };

    [[nodiscard]] MusicPageState BuildMusicPageState(const MusicPageInput& input);

    [[nodiscard]] ProductivityPageState BuildProductivityPageState(
        const ProductiveActivityInfo& info,
        const settings::ProductiveSettings& settings,
        bool appEnabled);

    [[nodiscard]] CreativePageState BuildCreativePageState(
        const lanes::CreativeLaneView& view,
        const settings::CreativeSettings& settings);

    struct HomePageInput
    {
        bool richPresenceEnabled{ true };
        bool motionEnabled{ true };
        bool discordConnected{ false };
        bool live{ false };
        media::BrowserHintPipeServer::Status bridge{};
        media::BrowserHintSnapshot hints{};
        std::wstring nativeHostRegistrationError;

        const MediaInfo& media;
        int positionSeconds{ -1 };
        int durationSeconds{ -1 };
        const std::wstring& mergeState;
        const media::MediaDecision& decision;

        const ProductiveActivityInfo& productive;
        bool productiveAppEnabled{ true };
        const settings::ProductiveSettings& productiveSettings;

        const lanes::CreativeLaneView& creative;
        const settings::CreativeSettings& creativeSettings;
    };

    [[nodiscard]] HomePageState BuildHomePageState(const HomePageInput& input);
}
