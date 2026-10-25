#include "media/BrowserHintMerger.h"

#include "TextUtilities.h"

#include <cstdlib>

namespace
{
    using lrp::media::BrowserHint;

    constexpr int kTimelineSlackSeconds = 5;

    bool IsYouTubeMusicHint(const BrowserHint& hint)
    {
        return
            lrp::ToLowerCopy(hint.siteKey) == L"youtube_music" ||
            lrp::ToLowerCopy(hint.rule).find(L"youtube-music") != std::wstring::npos;
    }

    bool HintTimelineFromClock(const BrowserHint& hint)
    {
        return lrp::ToLowerCopy(hint.rule).find(L"clock") != std::wstring::npos;
    }

    // YouTube Music's media element timeline is unreliable; only its player-bar clock is trusted.
    bool IsHighTrustTimeline(const BrowserHint& hint)
    {
        return hint.confidence >= 98 && (!IsYouTubeMusicHint(hint) || HintTimelineFromClock(hint));
    }

    bool ArtistsCompatible(const std::wstring& left, const std::wstring& right)
    {
        return left.empty() || right.empty() || lrp::TitlesLikelyMatch(left, right);
    }

    bool HasSiteIdentity(const BrowserHint& hint)
    {
        return !hint.siteKey.empty() || !hint.pageHost.empty();
    }

    std::chrono::seconds HintAge(const BrowserHint& hint, const lrp::media::MergeClock& clock)
    {
        return std::chrono::duration_cast<std::chrono::seconds>(clock.steadyNow - hint.updatedAt);
    }

    void AttributeToHint(MediaInfo& info, const BrowserHint& hint)
    {
        auto reason = hint.rule.empty() ? std::wstring(L"browser-hint") : hint.rule;
        if (!hint.siteKey.empty())
            reason += L"@" + hint.siteKey;

        info.sourceDisplayName = hint.service;
        if (info.sourceName.empty() && !hint.pageHost.empty())
            info.sourceName = hint.pageHost;
        info.detectedService = hint.service;
        info.detectionReason = L"extension:" + reason;
        info.detectionScore = (hint.confidence > 0) ? hint.confidence : 100;
        info.browserSession = true;
    }
}

namespace lrp::media
{
    const wchar_t* MergeModeToText(MergeMode mode) noexcept
    {
        switch (mode)
        {
        case MergeMode::DetectorOnly: return L"detector";
        case MergeMode::ExtensionApplied: return L"extension-applied";
        case MergeMode::ExtensionSynthesized: return L"extension-synthesized";
        case MergeMode::NoMedia: return L"no-media";
        default: return L"unknown";
        }
    }

    bool IsStrictHintMatch(const MediaInfo& session, const BrowserHint& hint)
    {
        return
            !hint.title.empty() &&
            TitlesLikelyMatch(session.title, hint.title) &&
            ArtistsCompatible(hint.artist, session.artist);
    }

    HintMatch MatchHintToBrowserSession(
        const MediaInfo& session,
        const BrowserHint& hint,
        const MergeClock& clock,
        bool allowWeakMatches)
    {
        if (IsStrictHintMatch(session, hint))
            return HintMatch::Strict;

        if (!allowWeakMatches)
            return HintMatch::None;

        const bool titleAvailable = !hint.title.empty();
        const bool nearDuration =
            hint.durationSeconds <= 0 ||
            static_cast<int>(session.duration.count()) <= 0 ||
            std::abs(static_cast<int>(session.duration.count()) - hint.durationSeconds) <= 8;

        if (titleAvailable && hint.confidence >= 85 && nearDuration)
            return HintMatch::Loose;

        if (titleAvailable && hint.confidence >= 95 && HintAge(hint, clock) <= std::chrono::seconds(6) && HasSiteIdentity(hint))
            return HintMatch::FreshHighConfidence;

        if (!titleAvailable && hint.confidence >= 90 && HasSiteIdentity(hint))
            return HintMatch::ServiceOnly;

        return HintMatch::None;
    }

    void ApplyHintToBrowserSession(MediaInfo& info, const BrowserHint& hint, HintMatch match, const MergeClock& clock)
    {
        if (match == HintMatch::None)
            return;

        if (match != HintMatch::ServiceOnly && !hint.title.empty())
        {
            const auto detectorPos = static_cast<int>(info.position.count());
            const auto detectorDur = static_cast<int>(info.duration.count());
            const bool detectorTimelineValid =
                detectorDur > 0 &&
                detectorPos >= 0 &&
                detectorPos <= (detectorDur + kTimelineSlackSeconds);

            const bool hintTimelineValid =
                hint.durationSeconds > 0 &&
                hint.positionSeconds >= 0 &&
                hint.positionSeconds <= (hint.durationSeconds + kTimelineSlackSeconds);

            const bool trustFreshStrictHintTimeline =
                match == HintMatch::Strict &&
                IsHighTrustTimeline(hint) &&
                HintAge(hint, clock) <= std::chrono::seconds(6);

            bool useHintTimeline = false;
            if (hintTimelineValid)
            {
                if (!detectorTimelineValid)
                {
                    useHintTimeline = true;
                }
                else
                {
                    const auto posDelta = std::abs(detectorPos - hint.positionSeconds);
                    const auto durDelta = std::abs(detectorDur - hint.durationSeconds);
                    const bool closeAgreement = (posDelta <= 20 && durDelta <= 20);
                    useHintTimeline = closeAgreement || trustFreshStrictHintTimeline;
                }
            }

            info.title = hint.title;
            if (!hint.artist.empty() || info.artist.empty())
                info.artist = hint.artist;
            if (!hint.album.empty() || info.albumTitle.empty())
                info.albumTitle = hint.album;

            info.isPlaying = hint.isPlaying;
            if (useHintTimeline)
            {
                info.position = std::chrono::seconds(hint.positionSeconds);
                info.duration = std::chrono::seconds(hint.durationSeconds);
                if (info.isPlaying)
                    info.startTime = clock.systemNow - info.position;
            }
            else if (info.isPlaying && info.startTime.time_since_epoch().count() <= 0)
            {
                info.startTime = clock.systemNow - info.position;
            }
        }

        AttributeToHint(info, hint);
    }

    MediaInfo SynthesizeMediaFromHint(const BrowserHint& hint, const MergeClock& clock)
    {
        MediaInfo info;
        info.title = hint.title;
        info.artist = hint.artist;
        info.albumTitle = hint.album;
        info.isPlaying = hint.isPlaying;
        if (hint.positionSeconds >= 0)
            info.position = std::chrono::seconds(hint.positionSeconds);
        if (hint.durationSeconds > 0)
            info.duration = std::chrono::seconds(hint.durationSeconds);
        if (info.isPlaying)
            info.startTime = clock.systemNow - info.position;

        AttributeToHint(info, hint);
        return info;
    }

    void ApplyTimelineDriftFallback(
        MediaInfo& merged,
        const MediaInfo& detectorInfo,
        const BrowserHint& hint,
        const MergeClock& clock)
    {
        if (merged.title.empty() ||
            detectorInfo.title.empty() ||
            !TitlesLikelyMatch(merged.title, detectorInfo.title) ||
            !ArtistsCompatible(merged.artist, detectorInfo.artist))
        {
            return;
        }

        const auto detectorPos = detectorInfo.position.count();
        const auto detectorDur = detectorInfo.duration.count();
        const auto hintPos = merged.position.count();
        const auto hintDur = merged.duration.count();

        const bool detectorTimelineValid =
            detectorDur > 0 && detectorPos >= 0 && detectorPos <= (detectorDur + kTimelineSlackSeconds);
        const bool hintTimelineValid =
            hintDur > 0 && hintPos >= 0 && hintPos <= (hintDur + kTimelineSlackSeconds);

        const bool hugeDurationDrift =
            detectorTimelineValid && hintTimelineValid && std::llabs(hintDur - detectorDur) > 90;
        const bool hugePositionDrift =
            detectorTimelineValid && hintTimelineValid && std::llabs(hintPos - detectorPos) > 90;

        const bool strongFreshHintTimeline =
            HintAge(hint, clock) <= std::chrono::seconds(6) &&
            IsHighTrustTimeline(hint) &&
            !hint.title.empty() &&
            TitlesLikelyMatch(hint.title, merged.title) &&
            ArtistsCompatible(hint.artist, merged.artist);

        if (!(hugeDurationDrift && hugePositionDrift && !strongFreshHintTimeline))
            return;

        merged.position = detectorInfo.position;
        merged.duration = detectorInfo.duration;
        merged.startTime = detectorInfo.startTime;

        if (!merged.detectionReason.empty())
            merged.detectionReason += L"|";
        merged.detectionReason += L"timeline-fallback:detector";
    }

    bool TryGetLiveHintTimeline(
        const MediaInfo& info,
        const BrowserHintSnapshot& hints,
        const MergeClock& clock,
        int& positionOut,
        int& durationOut)
    {
        positionOut = 0;
        durationOut = 0;

        if (info.title.empty() || !info.browserSession || !hints.extensionConnected || !hints.hasFreshHint)
            return false;

        const auto& hint = hints.hint;
        if (hint.title.empty())
            return false;

        if (hint.confidence > 0 && hint.confidence < 60)
            return false;

        const bool isYouTubeMusicHint =
            IsYouTubeMusicHint(hint) || ToLowerCopy(hint.service) == L"youtube music";
        if (isYouTubeMusicHint && (!HintTimelineFromClock(hint) || hint.confidence < 98))
            return false;

        if (!TitlesLikelyMatch(info.title, hint.title) || !ArtistsCompatible(hint.artist, info.artist))
            return false;

        if (hint.durationSeconds <= 0 || hint.positionSeconds < 0 ||
            hint.positionSeconds > (hint.durationSeconds + kTimelineSlackSeconds))
        {
            return false;
        }

        const auto age = HintAge(hint, clock);
        if (age > std::chrono::seconds(5))
            return false;

        auto effectivePos = hint.positionSeconds;
        if (hint.isPlaying && age.count() > 0)
            effectivePos += static_cast<int>(age.count());

        if (effectivePos < 0) effectivePos = 0;
        if (effectivePos > hint.durationSeconds) effectivePos = hint.durationSeconds;

        positionOut = effectivePos;
        durationOut = hint.durationSeconds;
        return true;
    }
}
