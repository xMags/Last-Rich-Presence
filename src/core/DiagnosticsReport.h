#pragma once

#include "ActivityLaneCoordinator.h"
#include "DiscordRPC.h"
#include "media/BrowserHintPipeServer.h"
#include "media/BrowserHintStore.h"
#include "media/MediaInfo.h"
#include "media/MediaSessionArbiter.h"

#include <cstddef>
#include <deque>
#include <string>

namespace lrp
{
    // Everything the "Export diagnostics" JSON snapshot contains.
    struct DiagnosticsReportInput
    {
        std::wstring generatedAtUtc;
        std::wstring mergeState;
        const MediaInfo& lastMedia;
        const media::MediaDecision& decision;
        size_t sessionCount{ 0 };
        media::BrowserHintPipeServer::Status bridge{};
        media::BrowserHintSnapshot hints{};
        DiscordRpcStatus mediaDiscord{};
        DiscordRpcStatus productiveDiscord{};
        DiscordRpcStatus creativeDiscord{};
        const ActivityLaneState& productiveLane;
        const ActivityLaneState& creativeLane;
        const std::deque<std::wstring>& logLines;
    };

    [[nodiscard]] std::wstring BuildDiagnosticsReportJson(const DiagnosticsReportInput& input);
}
