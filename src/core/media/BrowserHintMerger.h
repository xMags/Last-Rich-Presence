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
        DetectorOnly,         // desktop session shown as Windows reports it
        ExtensionApplied,     // browser session described by a matching extension hint
        ExtensionSynthesized, // no browser session; media built from the hint alone
        NoMedia
    };

    // How a hint was matched to a browser session (strongest first).
    enum class HintMatch
    {
        None,
        Strict,              // titles (and artists, when both known) agree
        Loose,               // high-confidence hint with a compatible duration
        FreshHighConfidence, // very recent, very confident hint from a known site
        ServiceOnly          // hint knows the site but not the track
    };

    [[nodiscard]] const wchar_t* MergeModeToText(MergeMode mode) noexcept;

    [[nodiscard]] bool IsStrictHintMatch(const MediaInfo& session, const BrowserHint& hint);

    // Strict matching only, or the full rule set. The weaker rules are only safe when
    // the hint cannot be confused with another browser session.
    [[nodiscard]] HintMatch MatchHintToBrowserSession(
        const MediaInfo& session,
        const BrowserHint& hint,
        const MergeClock& clock,
        bool allowWeakMatches);

    // Overlays the hint's title/artist/album/playback state onto the session, and its
    // timeline when the two timelines agree or the hint is trustworthy enough.
    void ApplyHintToBrowserSession(MediaInfo& session, const BrowserHint& hint, HintMatch match, const MergeClock& clock);

    [[nodiscard]] MediaInfo SynthesizeMediaFromHint(const BrowserHint& hint, const MergeClock& clock);

    // When the hint and the detector agree on the track but their timelines are wildly
    // apart (both position and duration off by more than 90 s), the detector timeline
    // wins unless the hint is fresh and from a high-trust timeline source.
    void ApplyTimelineDriftFallback(
        MediaInfo& merged,
        const MediaInfo& detectorInfo,
        const BrowserHint& hint,
        const MergeClock& clock);

    // Position/duration from a very fresh, matching hint for smooth UI progress.
    [[nodiscard]] bool TryGetLiveHintTimeline(
        const MediaInfo& info,
        const BrowserHintSnapshot& hints,
        const MergeClock& clock,
        int& positionOut,
        int& durationOut);
}
