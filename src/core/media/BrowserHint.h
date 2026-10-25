#pragma once

#include <chrono>
#include <cstdint>
#include <string>

namespace lrp::media
{
    // One playback hint reported by the browser companion extension for the tab it
    // considers most relevant. All string fields are already length-capped by the parser.
    struct BrowserHint
    {
        std::wstring siteKey;
        std::wstring pageHost;
        std::wstring service;
        std::wstring mediaKind;
        std::wstring title;
        std::wstring artist;
        std::wstring album;
        std::wstring rule;
        bool isPlaying{ false };
        int64_t sequence{ 0 };
        int positionSeconds{ 0 };
        int durationSeconds{ 0 };
        int confidence{ 0 };
        std::chrono::steady_clock::time_point updatedAt{};
    };

    // A decoded native-messaging payload: either a hint or an explicit "nothing playing".
    struct BrowserHintMessage
    {
        bool isClear{ false };
        BrowserHint hint;
    };

    // Content equality ignoring sequence and receive time; used to treat resent,
    // unchanged hints as keep-alives rather than updates.
    inline bool IsSameHintSnapshot(const BrowserHint& left, const BrowserHint& right) noexcept
    {
        return
            left.siteKey == right.siteKey &&
            left.pageHost == right.pageHost &&
            left.service == right.service &&
            left.mediaKind == right.mediaKind &&
            left.title == right.title &&
            left.artist == right.artist &&
            left.album == right.album &&
            left.rule == right.rule &&
            left.isPlaying == right.isPlaying &&
            left.positionSeconds == right.positionSeconds &&
            left.durationSeconds == right.durationSeconds &&
            left.confidence == right.confidence;
    }
}
