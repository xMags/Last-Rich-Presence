#pragma once

#include "media/BrowserHintMerger.h"
#include "media/BrowserHintStore.h"
#include "media/MediaInfo.h"
#include "media/MediaPrivacyFilter.h"
#include "media/MediaSourcePolicy.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lrp::media
{
    // One Windows media session as reported by MediaDetector. `info` already carries
    // the source identity (sourceName = app id, sourceKey, browserSession).
    struct MediaSessionSnapshot
    {
        MediaInfo info;
        bool isWindowsCurrent{ false };
        // Monotonic counter: higher means this session changed more recently.
        uint64_t lastChangeOrder{ 0 };
    };

    // A complete session list as published by MediaDetector. Lists are published from
    // several thread-pool threads, so they can reach the UI out of order; consumers
    // drop any update whose sequence is not newer than the last one they applied.
    struct MediaSessionUpdate
    {
        uint64_t sequence{ 0 };
        std::vector<MediaSessionSnapshot> sessions;
    };

    // Why the shown media was chosen, or why the most relevant session was hidden.
    enum class MediaVerdict
    {
        Shown,
        NoSessions,
        SourceDisabled,       // curated source switched off by the user
        SourceNotEnabled,     // discovered app not enabled yet
        BrowserNeedsHint,     // browser playing something the extension has not confirmed
        BrowserSiteDisabled,  // extension-confirmed site switched off by the user
        BrowserSiteUnknown,   // extension reported a site this app does not support
        HiddenByPrivacy       // allowed source, but content matched a privacy rule
    };

    struct MediaDecision
    {
        std::optional<MediaInfo> media;
        MergeMode mode{ MergeMode::NoMedia };
        MediaVerdict verdict{ MediaVerdict::NoSessions };
        PrivacyVerdict privacy{ PrivacyVerdict::Visible };
        // Display name of the session the verdict is about ("Spotify", "Chrome", ...).
        std::wstring subject;
    };

    struct MediaArbiterInput
    {
        const std::vector<MediaSessionSnapshot>& sessions;
        const MediaSourcePreferences& sources;
        const BrowserHintSnapshot& hints;
        const PrivacyFilterOptions& privacy;
        MergeClock clock;
    };

    // Pure decision function; see MediaSessionArbiter.cpp for the ordering rules.
    [[nodiscard]] MediaDecision DecideMedia(const MediaArbiterInput& input);

    [[nodiscard]] const wchar_t* MediaVerdictToText(MediaVerdict verdict) noexcept;

    // Short user-facing sentence, e.g. L"Chrome is hidden: no confirmed site from the browser extension".
    [[nodiscard]] std::wstring DescribeMediaDecision(const MediaDecision& decision);
}
