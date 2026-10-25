#include "pch.h"
#include "DiagnosticsReport.h"

#include <winrt/Windows.Data.Json.h>

namespace
{
    using winrt::Windows::Data::Json::JsonArray;
    using winrt::Windows::Data::Json::JsonObject;
    using winrt::Windows::Data::Json::JsonValue;

    JsonObject BuildDiscordStatusJson(const DiscordRpcStatus& status)
    {
        JsonObject json;
        json.Insert(L"connected", JsonValue::CreateBooleanValue(status.connected));
        json.Insert(L"running", JsonValue::CreateBooleanValue(status.running));
        json.Insert(L"lastResult", JsonValue::CreateStringValue(
            winrt::to_hstring(DiscordRPC::TransportResultLabel(status.lastResult))));
        json.Insert(L"retryCount", JsonValue::CreateNumberValue(static_cast<double>(status.retryCount)));
        json.Insert(L"lastSuccessfulHandshakeUnixSeconds",
            JsonValue::CreateNumberValue(static_cast<double>(status.lastSuccessfulHandshakeUnixSeconds)));
        json.Insert(L"lastDisconnectUnixSeconds",
            JsonValue::CreateNumberValue(static_cast<double>(status.lastDisconnectUnixSeconds)));
        json.Insert(L"lastErrorDetail", JsonValue::CreateStringValue(winrt::to_hstring(status.lastErrorDetail)));
        return json;
    }

    JsonObject BuildLaneJson(const lrp::ActivityLaneState& state)
    {
        JsonObject lane;
        lane.Insert(L"lastAction", JsonValue::CreateStringValue(lrp::ToSettingString(state.lastAction)));
        lane.Insert(L"lastReason", JsonValue::CreateStringValue(lrp::ToSettingString(state.lastReason)));
        lane.Insert(L"lastDecisionKey", JsonValue::CreateStringValue(state.lastDecisionKey));
        return lane;
    }
}

namespace lrp
{
    std::wstring BuildDiagnosticsReportJson(const DiagnosticsReportInput& input)
    {
        JsonObject root;
        root.Insert(L"schemaVersion", JsonValue::CreateNumberValue(1));
        root.Insert(L"generatedAtUtc", JsonValue::CreateStringValue(input.generatedAtUtc));
        root.Insert(L"mergeState", JsonValue::CreateStringValue(input.mergeState));

        JsonObject decision;
        decision.Insert(L"verdict", JsonValue::CreateStringValue(media::MediaVerdictToText(input.decision.verdict)));
        decision.Insert(L"subject", JsonValue::CreateStringValue(input.decision.subject));
        decision.Insert(L"description", JsonValue::CreateStringValue(media::DescribeMediaDecision(input.decision)));
        decision.Insert(L"sessionCount", JsonValue::CreateNumberValue(static_cast<double>(input.sessionCount)));
        root.Insert(L"mediaDecision", decision);

        const auto& lastMedia = input.lastMedia;
        JsonObject mediaJson;
        mediaJson.Insert(L"title", JsonValue::CreateStringValue(lastMedia.title));
        mediaJson.Insert(L"artist", JsonValue::CreateStringValue(lastMedia.artist));
        mediaJson.Insert(L"albumTitle", JsonValue::CreateStringValue(lastMedia.albumTitle));
        mediaJson.Insert(L"sourceName", JsonValue::CreateStringValue(lastMedia.sourceName));
        mediaJson.Insert(L"sourceDisplayName", JsonValue::CreateStringValue(lastMedia.sourceDisplayName));
        mediaJson.Insert(L"sourceKey", JsonValue::CreateStringValue(lastMedia.sourceKey));
        mediaJson.Insert(L"detectedService", JsonValue::CreateStringValue(lastMedia.detectedService));
        mediaJson.Insert(L"detectionReason", JsonValue::CreateStringValue(lastMedia.detectionReason));
        mediaJson.Insert(L"detectionScore", JsonValue::CreateNumberValue(lastMedia.detectionScore));
        mediaJson.Insert(L"isPlaying", JsonValue::CreateBooleanValue(lastMedia.isPlaying));
        mediaJson.Insert(L"positionSeconds", JsonValue::CreateNumberValue(static_cast<double>(lastMedia.position.count())));
        mediaJson.Insert(L"durationSeconds", JsonValue::CreateNumberValue(static_cast<double>(lastMedia.duration.count())));
        root.Insert(L"lastMedia", mediaJson);

        const auto& hints = input.hints;
        JsonObject bridge;
        bridge.Insert(L"started", JsonValue::CreateBooleanValue(input.bridge.started));
        bridge.Insert(L"binding", JsonValue::CreateBooleanValue(input.bridge.binding));
        bridge.Insert(L"extensionSeen", JsonValue::CreateBooleanValue(hints.extensionSeen));
        bridge.Insert(L"extensionConnected", JsonValue::CreateBooleanValue(hints.extensionConnected));
        bridge.Insert(L"hasHint", JsonValue::CreateBooleanValue(hints.hasFreshHint));
        bridge.Insert(L"lastAcceptedSequence", JsonValue::CreateNumberValue(static_cast<double>(hints.lastAcceptedSequence)));
        if (hints.hasFreshHint)
        {
            const auto& hintData = hints.hint;
            JsonObject hint;
            hint.Insert(L"siteKey", JsonValue::CreateStringValue(hintData.siteKey));
            hint.Insert(L"pageHost", JsonValue::CreateStringValue(hintData.pageHost));
            hint.Insert(L"service", JsonValue::CreateStringValue(hintData.service));
            hint.Insert(L"mediaKind", JsonValue::CreateStringValue(hintData.mediaKind));
            hint.Insert(L"rule", JsonValue::CreateStringValue(hintData.rule));
            hint.Insert(L"isPlaying", JsonValue::CreateBooleanValue(hintData.isPlaying));
            hint.Insert(L"sequence", JsonValue::CreateNumberValue(static_cast<double>(hintData.sequence)));
            hint.Insert(L"positionSeconds", JsonValue::CreateNumberValue(hintData.positionSeconds));
            hint.Insert(L"durationSeconds", JsonValue::CreateNumberValue(hintData.durationSeconds));
            hint.Insert(L"confidence", JsonValue::CreateNumberValue(hintData.confidence));
            bridge.Insert(L"hint", hint);
        }
        root.Insert(L"bridge", bridge);

        JsonObject discord;
        discord.Insert(L"media", BuildDiscordStatusJson(input.mediaDiscord));
        discord.Insert(L"productive", BuildDiscordStatusJson(input.productiveDiscord));
        discord.Insert(L"creative", BuildDiscordStatusJson(input.creativeDiscord));
        root.Insert(L"discord", discord);

        JsonObject lanes;
        lanes.Insert(L"productive", BuildLaneJson(input.productiveLane));
        lanes.Insert(L"creative", BuildLaneJson(input.creativeLane));
        root.Insert(L"lanes", lanes);

        JsonArray lines;
        for (const auto& line : input.logLines)
            lines.Append(JsonValue::CreateStringValue(line));
        root.Insert(L"logs", lines);

        return std::wstring(root.Stringify().c_str());
    }
}
