#pragma once

#include "media/BrowserHintStore.h"
#include "media/MediaInfo.h"

#include <chrono>

namespace lrp::media
{
    // Both clocks are passed explicitly so the merge rules are deterministic in tests.
    struct MergeClock
    {
        std::chrono::steady_clock::time_point steadyNow{};
        std::chrono::system_clock::time_point systemNow{};

        [[nodiscard]] static MergeClock Now()
        {
            return { std::chrono::steady_clock::now(), std::chrono::system_clock::now() };
        }
    };

    enum class MergeMode
    {
        DetectorOnly,
        ExtensionApplied,
        ExtensionSynthesized,
        ExtensionPending,
        NoMedia
    };

    struct MergeResult
    {
        MediaInfo media;
        MergeMode mode{ MergeMode::DetectorOnly };
        bool extensionConnected{ false };
        bool hintApplied{ false };
    };

    [[nodiscard]] const wchar_t* MergeModeToText(MergeMode mode) noexcept;

    // True when the session's source looks like a web browser.
    [[nodiscard]] bool IsBrowserMedia(const MediaInfo& info);

    // Overlays the browser hint on a detector snapshot when the acceptance rules
    // (strict title match, loose, fresh high-confidence, or service-only) allow it.
    // Returns true when the hint was applied or synthesized media from nothing.
    bool ApplyBrowserHintOverride(MediaInfo& info, const BrowserHintSnapshot& hints, const MergeClock& clock);

    // Full merge decision for one detector snapshot.
    [[nodiscard]] MergeResult ResolveMergePolicy(
        const MediaInfo& incoming,
        const BrowserHintSnapshot& hints,
        const MergeClock& clock);

    // When the hint and the detector agree on the track but their timelines are wildly
    // apart (both position and duration off by more than 90 s), the detector timeline
    // wins unless the hint is fresh and from a high-trust timeline source.
    void ApplyTimelineDriftFallback(
        MergeResult& merge,
        const MediaInfo& detectorInfo,
        const BrowserHintSnapshot& hints,
        const MergeClock& clock);

    // While a browser session waits for a matching hint, keep the previous duration and an
    // extrapolated position when the incoming timeline is obviously noise for the same track.
    void ApplyPendingTimelineContinuity(
        MergeResult& merge,
        const MediaInfo& previousMedia,
        const MergeClock& clock);

    // Position/duration from a very fresh, matching hint for smooth UI progress.
    [[nodiscard]] bool TryGetLiveHintTimeline(
        const MediaInfo& info,
        const BrowserHintSnapshot& hints,
        const MergeClock& clock,
        int& positionOut,
        int& durationOut);
}
