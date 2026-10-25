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

    std::wstring BuildExtensionReason(const BrowserHint& hint)
    {
        auto reason = hint.rule.empty() ? std::wstring(L"browser-hint") : hint.rule;
        if (!hint.siteKey.empty())
            reason += L"@" + hint.siteKey;
        return L"extension:" + reason;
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
        case MergeMode::ExtensionPending: return L"extension-pending";
        case MergeMode::NoMedia: return L"no-media";
        default: return L"unknown";
        }
    }

    bool IsBrowserMedia(const MediaInfo& info)
    {
        auto source = ToLowerCopy(info.sourceName + L" " + info.sourceDisplayName);
        return
            source.find(L"chrome") != std::wstring::npos ||
            source.find(L"edge") != std::wstring::npos ||
            source.find(L"firefox") != std::wstring::npos ||
            source.find(L"brave") != std::wstring::npos ||
            source.find(L"opera") != std::wstring::npos ||
            source.find(L"vivaldi") != std::wstring::npos ||
            source.find(L"web player") != std::wstring::npos;
    }

    bool ApplyBrowserHintOverride(MediaInfo& info, const BrowserHintSnapshot& hints, const MergeClock& clock)
    {
        auto freshHint = hints.FreshHint();
        if (!freshHint)
            return false;

        const auto& hint = *freshHint;

        if (info.title.empty())
        {
            const bool sourceLooksBrowserOrUnknown =
                info.sourceName.empty() ||
                info.sourceDisplayName.empty() ||
                IsBrowserMedia(info);

            if (!sourceLooksBrowserOrUnknown || hint.title.empty())
                return false;

            info.title = hint.title;
            if (info.artist.empty()) info.artist = hint.artist;
            if (info.albumTitle.empty()) info.albumTitle = hint.album;

            auto lowerSource = ToLowerCopy(info.sourceDisplayName);
            if (info.sourceDisplayName.empty() || lowerSource == L"web player")
                info.sourceDisplayName = hint.service;

            if (info.sourceName.empty() && !hint.pageHost.empty())
                info.sourceName = hint.pageHost;

            info.detectedService = hint.service;
            info.detectionReason = BuildExtensionReason(hint);
            info.detectionScore = (hint.confidence > 0) ? hint.confidence : 100;

            info.isPlaying = hint.isPlaying;
            if (hint.positionSeconds >= 0)
                info.position = std::chrono::seconds(hint.positionSeconds);
            if (hint.durationSeconds > 0)
                info.duration = std::chrono::seconds(hint.durationSeconds);
            if (info.isPlaying)
                info.startTime = clock.systemNow - info.position;

            return true;
        }

        if (!IsBrowserMedia(info))
            return false;

        const bool titleAvailable = !hint.title.empty();
        const bool titleMatch = titleAvailable && TitlesLikelyMatch(info.title, hint.title);
        const bool artistMatch = ArtistsCompatible(hint.artist, info.artist);

        const bool durationAvailable = hint.durationSeconds > 0;
        const bool nearDuration =
            !durationAvailable ||
            static_cast<int>(info.duration.count()) <= 0 ||
            std::abs(static_cast<int>(info.duration.count()) - hint.durationSeconds) <= 8;

        const auto hintAge = std::chrono::duration_cast<std::chrono::seconds>(clock.steadyNow - hint.updatedAt);

        const auto lowerSource = ToLowerCopy(info.sourceDisplayName);
        const bool weakEligible = lowerSource.empty() || lowerSource == L"web player";
        const bool hasSiteIdentity = !hint.siteKey.empty() || !hint.pageHost.empty();

        const bool strictAccepted = titleMatch && artistMatch;
        const bool looseAccepted = titleAvailable && weakEligible && hint.confidence >= 85 && nearDuration;
        const bool freshHighConfidenceAccepted =
            titleAvailable &&
            hint.confidence >= 95 &&
            hintAge <= std::chrono::seconds(6) &&
            hasSiteIdentity;
        const bool serviceOnlyAccepted =
            !titleAvailable &&
            weakEligible &&
            hint.confidence >= 90 &&
            hasSiteIdentity;

        if (!(strictAccepted || looseAccepted || freshHighConfidenceAccepted || serviceOnlyAccepted))
            return false;

        if (titleAvailable && (strictAccepted || looseAccepted || freshHighConfidenceAccepted))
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
                strictAccepted &&
                IsHighTrustTimeline(hint) &&
                hintAge <= std::chrono::seconds(6);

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

        info.sourceDisplayName = hint.service;
        if (info.sourceName.empty() && !hint.pageHost.empty())
            info.sourceName = hint.pageHost;
        info.detectedService = hint.service;
        info.detectionReason = BuildExtensionReason(hint);
        info.detectionScore = (hint.confidence > 0) ? hint.confidence : 100;
        return true;
    }

    MergeResult ResolveMergePolicy(const MediaInfo& incoming, const BrowserHintSnapshot& hints, const MergeClock& clock)
    {
        MergeResult result;
        result.media = incoming;
        result.extensionConnected = hints.extensionConnected;
        result.hintApplied = ApplyBrowserHintOverride(result.media, hints, clock);

        if (result.hintApplied)
        {
            result.mode = incoming.title.empty() ? MergeMode::ExtensionSynthesized : MergeMode::ExtensionApplied;
            return result;
        }

        if (incoming.title.empty())
        {
            result.mode = MergeMode::NoMedia;
            return result;
        }

        if (result.extensionConnected && IsBrowserMedia(result.media))
        {
            if (!hints.FreshHint() && !result.media.isPlaying)
            {
                result.media = {};
                result.mode = MergeMode::NoMedia;
                return result;
            }

            result.media.detectionReason = L"extension:pending";
            if (result.media.detectionScore < 30)
                result.media.detectionScore = 30;
            result.mode = MergeMode::ExtensionPending;
            return result;
        }

        result.mode = MergeMode::DetectorOnly;
        return result;
    }

    void ApplyTimelineDriftFallback(
        MergeResult& merge,
        const MediaInfo& detectorInfo,
        const BrowserHintSnapshot& hints,
        const MergeClock& clock)
    {
        if (merge.mode != MergeMode::ExtensionApplied ||
            !IsBrowserMedia(merge.media) ||
            !IsBrowserMedia(detectorInfo) ||
            merge.media.title.empty() ||
            detectorInfo.title.empty() ||
            !TitlesLikelyMatch(merge.media.title, detectorInfo.title))
        {
            return;
        }

        if (!ArtistsCompatible(merge.media.artist, detectorInfo.artist))
            return;

        const auto detectorPos = detectorInfo.position.count();
        const auto detectorDur = detectorInfo.duration.count();
        const auto hintPos = merge.media.position.count();
        const auto hintDur = merge.media.duration.count();

        const bool detectorTimelineValid =
            detectorDur > 0 && detectorPos >= 0 && detectorPos <= (detectorDur + kTimelineSlackSeconds);
        const bool hintTimelineValid =
            hintDur > 0 && hintPos >= 0 && hintPos <= (hintDur + kTimelineSlackSeconds);

        const bool hugeDurationDrift =
            detectorTimelineValid && hintTimelineValid && std::llabs(hintDur - detectorDur) > 90;
        const bool hugePositionDrift =
            detectorTimelineValid && hintTimelineValid && std::llabs(hintPos - detectorPos) > 90;

        bool strongFreshHintTimeline = false;
        if (hints.extensionConnected && hints.hasFreshHint)
        {
            const auto& hint = hints.hint;
            const auto hintAge = std::chrono::duration_cast<std::chrono::seconds>(clock.steadyNow - hint.updatedAt);
            const bool titleAligned = !hint.title.empty() && TitlesLikelyMatch(hint.title, merge.media.title);
            const bool artistAligned = ArtistsCompatible(hint.artist, merge.media.artist);

            strongFreshHintTimeline =
                hintAge <= std::chrono::seconds(6) &&
                IsHighTrustTimeline(hint) &&
                titleAligned &&
                artistAligned;
        }

        if (!(hugeDurationDrift && hugePositionDrift && !strongFreshHintTimeline))
            return;

        merge.media.position = detectorInfo.position;
        merge.media.duration = detectorInfo.duration;
        merge.media.startTime = detectorInfo.startTime;

        if (!merge.media.detectionReason.empty())
            merge.media.detectionReason += L"|";
        merge.media.detectionReason += L"timeline-fallback:detector";
    }

    void ApplyPendingTimelineContinuity(MergeResult& merge, const MediaInfo& previousMedia, const MergeClock& clock)
    {
        if (merge.mode != MergeMode::ExtensionPending ||
            !IsBrowserMedia(merge.media) ||
            previousMedia.title.empty() ||
            !TitlesLikelyMatch(merge.media.title, previousMedia.title))
        {
            return;
        }

        if (!ArtistsCompatible(merge.media.artist, previousMedia.artist))
            return;

        const auto incomingDur = merge.media.duration.count();
        const auto previousDur = previousMedia.duration.count();
        const auto incomingPos = merge.media.position.count();
        const auto previousPos = previousMedia.position.count();
        auto previousEstimatedPos = previousPos;

        if (previousMedia.isPlaying && previousMedia.startTime.time_since_epoch().count() > 0)
        {
            const auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(clock.systemNow - previousMedia.startTime).count();
            if (elapsed > 0)
                previousEstimatedPos = elapsed;
        }

        const bool positionContinuous = std::llabs(incomingPos - previousEstimatedPos) <= 20;
        const bool incomingDurationMissing = incomingDur <= 0;
        const bool incomingPositionInvalid = incomingDur > 0 && incomingPos > (incomingDur + kTimelineSlackSeconds);
        const bool likelyDurationNoise =
            previousDur > 0 &&
            incomingDur > (previousDur + 45) &&
            std::llabs(incomingPos - previousPos) <= 5;

        const bool durationLooksBad =
            previousDur > 0 &&
            positionContinuous &&
            (incomingDurationMissing || incomingPositionInvalid || likelyDurationNoise);

        if (!durationLooksBad)
            return;

        merge.media.duration = previousMedia.duration;

        if (merge.media.isPlaying && previousMedia.startTime.time_since_epoch().count() > 0)
        {
            auto estimated = std::chrono::duration_cast<std::chrono::seconds>(clock.systemNow - previousMedia.startTime);
            if (estimated.count() < 0)
                estimated = std::chrono::seconds(0);
            if (merge.media.duration.count() > 0 && estimated > merge.media.duration)
                estimated = merge.media.duration;

            merge.media.position = estimated;
            merge.media.startTime = clock.systemNow - estimated;
        }
        else
        {
            merge.media.position = previousMedia.position;
            merge.media.startTime = previousMedia.startTime;
        }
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

        if (info.title.empty() || !hints.extensionConnected || !hints.hasFreshHint)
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

        const auto age = std::chrono::duration_cast<std::chrono::seconds>(clock.steadyNow - hint.updatedAt);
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
