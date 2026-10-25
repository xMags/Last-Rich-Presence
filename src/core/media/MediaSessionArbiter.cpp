#include "media/MediaSessionArbiter.h"

#include <tuple>

namespace
{
    using lrp::media::BrowserHint;
    using lrp::media::MediaDecision;
    using lrp::media::MediaVerdict;
    using lrp::media::MergeMode;
    using lrp::media::PrivacyVerdict;
    using lrp::media::SourceVerdict;

    struct Ranking
    {
        bool isPlaying{ false };
        bool isWindowsCurrent{ false };
        uint64_t lastChangeOrder{ 0 };

        // Playing beats paused; then the session Windows itself considers current;
        // then whichever changed most recently.
        [[nodiscard]] bool OutranksOrEquals(const Ranking& other) const noexcept
        {
            return std::tie(isPlaying, isWindowsCurrent, lastChangeOrder) >=
                std::tie(other.isPlaying, other.isWindowsCurrent, other.lastChangeOrder);
        }
    };

    struct Candidate
    {
        MediaInfo media;
        MergeMode mode{ MergeMode::DetectorOnly };
        Ranking rank;
    };

    struct Rejection
    {
        MediaVerdict verdict{ MediaVerdict::NoSessions };
        PrivacyVerdict privacy{ PrivacyVerdict::Visible };
        std::wstring subject;
        Ranking rank;
    };

    Ranking RankOf(const lrp::media::MediaSessionSnapshot& session)
    {
        return { session.info.isPlaying, session.isWindowsCurrent, session.lastChangeOrder };
    }

    MediaVerdict ToMediaVerdict(SourceVerdict verdict) noexcept
    {
        switch (verdict)
        {
        case SourceVerdict::CatalogDisabled: return MediaVerdict::SourceDisabled;
        case SourceVerdict::DiscoveredDisabled: return MediaVerdict::SourceNotEnabled;
        case SourceVerdict::UnknownSource: return MediaVerdict::SourceNotEnabled;
        case SourceVerdict::BrowserNeedsHint: return MediaVerdict::BrowserNeedsHint;
        case SourceVerdict::BrowserSiteDisabled: return MediaVerdict::BrowserSiteDisabled;
        case SourceVerdict::BrowserSiteUnknown: return MediaVerdict::BrowserSiteUnknown;
        default: return MediaVerdict::Shown;
        }
    }

    template <typename T>
    const T* BestByRank(const std::vector<T>& items)
    {
        const T* best = nullptr;
        for (const auto& item : items)
        {
            if (!best || !best->rank.OutranksOrEquals(item.rank))
                best = &item;
        }
        return best;
    }
}

namespace lrp::media
{
    MediaDecision DecideMedia(const MediaArbiterInput& input)
    {
        const auto& sessions = input.sessions;
        const auto& clock = input.clock;
        const auto freshHint = input.hints.FreshHint();

        std::vector<Candidate> candidates;
        std::vector<Rejection> rejections;

        // --- Bind the extension hint to at most one browser session ---------------
        // The extension reports only its best tab, so the hint can describe at most one
        // session. A strict title match is unambiguous; the weaker rules are only used
        // when there is a single browser session it could possibly describe.
        std::vector<size_t> titledBrowserSessions;
        for (size_t index = 0; index < sessions.size(); ++index)
        {
            if (sessions[index].info.browserSession && !sessions[index].info.title.empty())
                titledBrowserSessions.push_back(index);
        }

        std::optional<size_t> boundSession;
        HintMatch boundMatch = HintMatch::None;
        if (freshHint)
        {
            for (auto index : titledBrowserSessions)
            {
                if (IsStrictHintMatch(sessions[index].info, *freshHint))
                {
                    boundSession = index;
                    boundMatch = HintMatch::Strict;
                    break;
                }
            }

            if (!boundSession && titledBrowserSessions.size() == 1)
            {
                auto index = titledBrowserSessions.front();
                auto match = MatchHintToBrowserSession(sessions[index].info, *freshHint, clock, true);
                if (match != HintMatch::None)
                {
                    boundSession = index;
                    boundMatch = match;
                }
            }
        }

        const auto siteVerdict = freshHint
            ? EvaluateBrowserSite(input.sources, freshHint->siteKey)
            : SourceVerdict::BrowserNeedsHint;
        const auto* siteEntry = freshHint ? FindCatalogEntryForSite(freshHint->siteKey) : nullptr;
        const std::wstring siteName = siteEntry
            ? std::wstring(siteEntry->displayName)
            : (freshHint ? freshHint->service : std::wstring{});

        auto addHintCandidate = [&](MediaInfo media, MergeMode mode, Ranking rank, const MediaInfo* rawSession)
        {
            media.sourceKey = std::wstring(siteEntry->key);
            media.sourceDisplayName = std::wstring(siteEntry->displayName);

            auto privacy = EvaluatePrivacy(media, &*freshHint, input.privacy);
            if (privacy == PrivacyVerdict::Visible && rawSession && IsBlockedMessengerMedia(*rawSession))
                privacy = PrivacyVerdict::MessengerBlocked;

            if (privacy != PrivacyVerdict::Visible)
            {
                rejections.push_back({ MediaVerdict::HiddenByPrivacy, privacy, siteName, rank });
                return;
            }

            candidates.push_back({ std::move(media), mode, rank });
        };

        // --- Evaluate every titled session against the allowlist ------------------
        for (size_t index = 0; index < sessions.size(); ++index)
        {
            const auto& session = sessions[index];
            if (session.info.title.empty())
                continue;

            const auto rank = RankOf(session);

            if (session.info.browserSession)
            {
                if (!boundSession || *boundSession != index)
                {
                    rejections.push_back({ MediaVerdict::BrowserNeedsHint, PrivacyVerdict::Visible, session.info.sourceDisplayName, rank });
                    continue;
                }

                if (siteVerdict != SourceVerdict::Allowed)
                {
                    rejections.push_back({ ToMediaVerdict(siteVerdict), PrivacyVerdict::Visible, siteName, rank });
                    continue;
                }

                auto merged = session.info;
                ApplyHintToBrowserSession(merged, *freshHint, boundMatch, clock);
                ApplyTimelineDriftFallback(merged, session.info, *freshHint, clock);
                addHintCandidate(std::move(merged), MergeMode::ExtensionApplied, rank, &session.info);
                continue;
            }

            const auto identity = IdentifyMediaSource(session.info.sourceName);
            const auto verdict = EvaluateDesktopSource(input.sources, identity);
            if (verdict != SourceVerdict::Allowed)
            {
                rejections.push_back({ ToMediaVerdict(verdict), PrivacyVerdict::Visible, session.info.sourceDisplayName, rank });
                continue;
            }

            const auto privacy = EvaluatePrivacy(session.info, nullptr, input.privacy);
            if (privacy != PrivacyVerdict::Visible)
            {
                rejections.push_back({ MediaVerdict::HiddenByPrivacy, privacy, session.info.sourceDisplayName, rank });
                continue;
            }

            candidates.push_back({ session.info, MergeMode::DetectorOnly, rank });
        }

        // --- A hint with no browser session to describe stands on its own -----------
        // Some web players never register a Windows media session. Only synthesize when
        // no titled browser session exists, so the hint cannot be mistaken for a tab
        // that is showing something else.
        if (freshHint && !boundSession && titledBrowserSessions.empty() && !freshHint->title.empty())
        {
            const Ranking rank{ freshHint->isPlaying, false, 0 };
            if (siteVerdict == SourceVerdict::Allowed)
                addHintCandidate(SynthesizeMediaFromHint(*freshHint, clock), MergeMode::ExtensionSynthesized, rank, nullptr);
            else
                rejections.push_back({ ToMediaVerdict(siteVerdict), PrivacyVerdict::Visible, siteName, rank });
        }

        MediaDecision decision;
        if (const auto* best = BestByRank(candidates))
        {
            decision.media = best->media;
            decision.mode = best->mode;
            decision.verdict = MediaVerdict::Shown;
            decision.subject = best->media.sourceDisplayName;
            return decision;
        }

        decision.mode = MergeMode::NoMedia;
        if (const auto* hidden = BestByRank(rejections))
        {
            decision.verdict = hidden->verdict;
            decision.privacy = hidden->privacy;
            decision.subject = hidden->subject;
        }
        return decision;
    }

    const wchar_t* MediaVerdictToText(MediaVerdict verdict) noexcept
    {
        switch (verdict)
        {
        case MediaVerdict::Shown: return L"shown";
        case MediaVerdict::NoSessions: return L"no-sessions";
        case MediaVerdict::SourceDisabled: return L"source-disabled";
        case MediaVerdict::SourceNotEnabled: return L"source-not-enabled";
        case MediaVerdict::BrowserNeedsHint: return L"browser-needs-hint";
        case MediaVerdict::BrowserSiteDisabled: return L"browser-site-disabled";
        case MediaVerdict::BrowserSiteUnknown: return L"browser-site-unknown";
        case MediaVerdict::HiddenByPrivacy: return L"hidden-by-privacy";
        default: return L"unknown";
        }
    }

    std::wstring DescribeMediaDecision(const MediaDecision& decision)
    {
        const std::wstring subject = decision.subject.empty() ? std::wstring(L"This source") : decision.subject;

        switch (decision.verdict)
        {
        case MediaVerdict::Shown:
            return L"Showing " + subject;
        case MediaVerdict::NoSessions:
            return L"Nothing is playing";
        case MediaVerdict::SourceDisabled:
        case MediaVerdict::BrowserSiteDisabled:
            return subject + L" is hidden: turned off in Players & services";
        case MediaVerdict::SourceNotEnabled:
            return subject + L" is hidden: not enabled in Discovered apps";
        case MediaVerdict::BrowserNeedsHint:
            return subject + L" is hidden: no supported site confirmed by the browser extension";
        case MediaVerdict::BrowserSiteUnknown:
            return subject + L" is hidden: this site is not supported";
        case MediaVerdict::HiddenByPrivacy:
            switch (decision.privacy)
            {
            case PrivacyVerdict::MessengerBlocked:
                return subject + L" is hidden: messaging apps are never shown";
            case PrivacyVerdict::BlockedTerm:
                return subject + L" is hidden: matches your blocked apps/sites list";
            case PrivacyVerdict::SensitiveKeyword:
                return subject + L" is hidden: matches the sensitive keyword filter";
            default:
                return subject + L" is hidden by privacy settings";
            }
        default:
            return subject + L" is hidden";
        }
    }
}
