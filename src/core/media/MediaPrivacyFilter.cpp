#include "media/MediaPrivacyFilter.h"

#include "TextUtilities.h"

#include <array>
#include <string_view>

namespace
{
    constexpr std::array<std::wstring_view, 4> kMessengerTokens{
        L"whatsapp", L"telegram", L"web.whatsapp", L"t.me"
    };

    constexpr std::array<std::wstring_view, 7> kBrowserTokens{
        L"chrome", L"edge", L"firefox", L"brave", L"opera", L"vivaldi", L"web player"
    };

    constexpr std::array<std::wstring_view, 47> kSensitiveKeywords{
        L"pornhub", L"xvideos", L"xnxx", L"xhamster", L"redtube", L"youporn",
        L"xnxx.com", L"xvideos.com", L"xhamster.com", L"redtube.com", L"youporn.com",
        L"youporn", L"spankbang", L"tube8", L"beeg", L"tnaflix", L"sunporno",
        L"eporner", L"hclips", L"drtuber", L"porn.com", L"pornhd", L"youjizz",
        L"hqporner", L"camsoda", L"chaturbate", L"stripchat", L"cam4", L"myfreecams",
        L"onlyfans", L"fansly", L"manyvids", L"brazzers", L"bangbros", L"naughtyamerica",
        L"realitykings", L"mofos", L"evilangel", L"vixen", L"hentai", L"rule34",
        L"nsfw", L"adult video", L"adult site", L"sex video", L"porn", L"xxx"
    };

    template <size_t N>
    bool ContainsAny(const std::wstring& lowerText, const std::array<std::wstring_view, N>& tokens)
    {
        for (auto token : tokens)
        {
            if (lowerText.find(token) != std::wstring::npos)
                return true;
        }
        return false;
    }
}

namespace lrp::media
{
    PrivacyVerdict EvaluatePrivacy(const MediaInfo& media, const BrowserHint* boundHint, const PrivacyFilterOptions& options)
    {
        if (IsBlockedMessengerMedia(media) || (boundHint && IsBlockedMessengerHint(*boundHint)))
            return PrivacyVerdict::MessengerBlocked;

        const auto blob = BuildMediaSearchBlob(media);
        if (!options.blockedTerms.empty() && MatchesAnyBlockedTerm(blob, options.blockedTerms))
            return PrivacyVerdict::BlockedTerm;

        if (options.sensitiveKeywordFilter && ContainsSensitiveKeyword(blob))
            return PrivacyVerdict::SensitiveKeyword;

        return PrivacyVerdict::Visible;
    }

    bool IsBlockedMessengerMedia(const MediaInfo& info)
    {
        auto sourceBlob = ToLowerCopy(
            info.sourceName + L" " +
            info.sourceDisplayName + L" " +
            info.detectedService + L" " +
            info.detectionReason);

        if (ContainsAny(sourceBlob, kMessengerTokens))
            return true;

        // Browser sessions can surface generic source labels (e.g. Web Player),
        // so also guard against messenger terms leaking through media metadata.
        if (!info.browserSession && !ContainsAny(sourceBlob, kBrowserTokens))
            return false;

        auto metadataBlob = ToLowerCopy(info.title + L" " + info.artist + L" " + info.albumTitle);
        return ContainsAny(metadataBlob, kMessengerTokens);
    }

    bool IsBlockedMessengerHint(const BrowserHint& hint)
    {
        auto hintBlob = ToLowerCopy(hint.pageHost + L" " + hint.siteKey + L" " + hint.service);
        return ContainsAny(hintBlob, kMessengerTokens);
    }

    std::wstring BuildMediaSearchBlob(const MediaInfo& info)
    {
        std::wstring blob;
        blob.reserve(
            info.title.size() + info.artist.size() + info.albumTitle.size() +
            info.sourceName.size() + info.sourceDisplayName.size() +
            info.detectedService.size() + info.detectionReason.size() + 16);

        blob += info.title;
        blob += L"\n";
        blob += info.artist;
        blob += L"\n";
        blob += info.albumTitle;
        blob += L"\n";
        blob += info.sourceName;
        blob += L"\n";
        blob += info.sourceDisplayName;
        blob += L"\n";
        blob += info.detectedService;
        blob += L"\n";
        blob += info.detectionReason;

        return ToLowerCopy(std::move(blob));
    }

    bool MatchesAnyBlockedTerm(const std::wstring& lowerBlob, const std::vector<std::wstring>& blockedTerms)
    {
        for (const auto& rawTerm : blockedTerms)
        {
            auto term = ToLowerCopy(rawTerm);
            if (term.empty())
                continue;

            if (lowerBlob.find(term) != std::wstring::npos)
                return true;
        }

        return false;
    }

    bool ContainsSensitiveKeyword(const std::wstring& lowerBlob)
    {
        return ContainsAny(lowerBlob, kSensitiveKeywords);
    }
}
