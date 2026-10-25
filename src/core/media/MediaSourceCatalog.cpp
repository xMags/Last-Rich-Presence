#include "media/MediaSourceCatalog.h"

#include "TextUtilities.h"

#include <array>

namespace
{
    using lrp::media::MediaCatalogEntry;
    using lrp::media::MediaKind;

    constexpr size_t kMaxNormalizedAppIdLength = 256;

    // Desktop app ids are matched by substring on the normalized id, the same way
    // the pre-allowlist source resolver identified players.
    // Installed web apps (PWAs) report ids such as "music.youtube.com-5929F88E_...!App",
    // so a service's host name doubles as a token where it has one.
    constexpr std::array<std::wstring_view, 1> kSpotifyTokens{ L"spotify" };
    constexpr std::array<std::wstring_view, 3> kAppleMusicTokens{ L"applemusic", L"apple music", L"music.apple.com" };
    constexpr std::array<std::wstring_view, 1> kITunesTokens{ L"itunes" };
    constexpr std::array<std::wstring_view, 6> kYouTubeMusicTokens{
        L"youtube-music", L"youtubemusic", L"ytmusic", L"youtube music", L"youtube_music", L"music.youtube.com" };
    constexpr std::array<std::wstring_view, 1> kYouTubeTokens{ L"youtube" };
    constexpr std::array<std::wstring_view, 4> kAmazonMusicTokens{
        L"amazonmusic", L"amazon music", L"amazon.music", L"music.amazon." };
    constexpr std::array<std::wstring_view, 1> kDeezerTokens{ L"deezer" };
    constexpr std::array<std::wstring_view, 1> kTidalTokens{ L"tidal" };
    constexpr std::array<std::wstring_view, 1> kSoundCloudTokens{ L"soundcloud" };
    constexpr std::array<std::wstring_view, 1> kBandcampTokens{ L"bandcamp" };
    constexpr std::array<std::wstring_view, 2> kJioSaavnTokens{ L"jiosaavn", L"saavn" };
    constexpr std::array<std::wstring_view, 1> kGaanaTokens{ L"gaana" };
    constexpr std::array<std::wstring_view, 1> kWynkTokens{ L"wynk" };
    constexpr std::array<std::wstring_view, 1> kPandoraTokens{ L"pandora" };
    constexpr std::array<std::wstring_view, 1> kQobuzTokens{ L"qobuz" };
    constexpr std::array<std::wstring_view, 1> kAudiomackTokens{ L"audiomack" };
    constexpr std::array<std::wstring_view, 1> kAnghamiTokens{ L"anghami" };
    constexpr std::array<std::wstring_view, 1> kKkboxTokens{ L"kkbox" };
    // Not "yandex" alone: that prefix is the Yandex browser. The Cyrillic tokens match the
    // desktop app's executable, named "Yandex Music" in Russian; both cases are listed because towlower only
    // folds non-ASCII letters under some C runtime locales.
    constexpr std::array<std::wstring_view, 4> kYandexMusicTokens{
        L"yandex.music",
        L"yandex.desktop.music",
        L"\u044f\u043d\u0434\u0435\u043a\u0441 \u043c\u0443\u0437\u044b\u043a\u0430",
        L"\u042f\u043d\u0434\u0435\u043a\u0441 \u041c\u0443\u0437\u044b\u043a\u0430" };
    constexpr std::array<std::wstring_view, 1> kNetEaseCloudMusicTokens{ L"cloudmusic" };
    constexpr std::array<std::wstring_view, 1> kQqMusicTokens{ L"qqmusic" };
    constexpr std::array<std::wstring_view, 1> kKuGouTokens{ L"kugou" };
    constexpr std::array<std::wstring_view, 1> kMelonTokens{ L"kakaoent.melon" };
    constexpr std::array<std::wstring_view, 1> kSiriusXmTokens{ L"siriusxm" };
    constexpr std::array<std::wstring_view, 1> kIdagioTokens{ L"idagio" };
    constexpr std::array<std::wstring_view, 1> kCiderTokens{ L"cider" };
    constexpr std::array<std::wstring_view, 1> kSpotubeTokens{ L"spotube" };
    constexpr std::array<std::wstring_view, 1> kPlexampTokens{ L"plexamp" };
    constexpr std::array<std::wstring_view, 1> kRoonTokens{ L"roon" };
    constexpr std::array<std::wstring_view, 1> kFeishinTokens{ L"feishin" };
    constexpr std::array<std::wstring_view, 1> kSupersonicTokens{ L"supersonic" };
    constexpr std::array<std::wstring_view, 1> kSonixdTokens{ L"sonixd" };
    constexpr std::array<std::wstring_view, 1> kFinampTokens{ L"finamp" };
    constexpr std::array<std::wstring_view, 1> kMediaPlayerTokens{ L"zunemusic" };
    constexpr std::array<std::wstring_view, 1> kFoobarTokens{ L"foobar2000" };
    constexpr std::array<std::wstring_view, 1> kMusicBeeTokens{ L"musicbee" };
    constexpr std::array<std::wstring_view, 1> kMediaMonkeyTokens{ L"mediamonkey" };
    constexpr std::array<std::wstring_view, 1> kAimpTokens{ L"aimp" };
    constexpr std::array<std::wstring_view, 1> kWinampTokens{ L"winamp" };
    constexpr std::array<std::wstring_view, 1> kWacupTokens{ L"wacup" };
    constexpr std::array<std::wstring_view, 1> kStrawberryTokens{ L"strawberry" };
    constexpr std::array<std::wstring_view, 1> kDopamineTokens{ L"dopamine" };
    constexpr std::array<std::wstring_view, 1> kHarmonoidTokens{ L"harmonoid" };
    constexpr std::array<std::wstring_view, 1> kAudaciousTokens{ L"audacious" };
    constexpr std::array<std::wstring_view, 1> kTauonTokens{ L"tauon" };
    constexpr std::array<std::wstring_view, 1> kFooyinTokens{ L"fooyin" };
    constexpr std::array<std::wstring_view, 1> kVlcTokens{ L"vlc" };

    // Order matters for matching: more specific services first (YouTube Music before YouTube).
    // Sources without curated Discord art use the generic "music" asset.
    const auto kCatalog = std::to_array<MediaCatalogEntry>({
        { L"spotify", L"Spotify", L"spotify", MediaKind::Music, "spotify", kSpotifyTokens },
        { L"apple_music", L"Apple Music", L"apple_music", MediaKind::Music, "applemusic", kAppleMusicTokens },
        { L"itunes", L"iTunes", L"", MediaKind::Music, "itunes", kITunesTokens },
        { L"youtube_music", L"YouTube Music", L"youtube_music", MediaKind::Music, "youtubemusic", kYouTubeMusicTokens },
        { L"youtube", L"YouTube", L"youtube", MediaKind::Video, "youtube", kYouTubeTokens },
        { L"amazon_music", L"Amazon Music", L"amazon_music", MediaKind::Music, "amazon", kAmazonMusicTokens },
        { L"deezer", L"Deezer", L"deezer", MediaKind::Music, "deezer", kDeezerTokens },
        { L"tidal", L"TIDAL", L"tidal", MediaKind::Music, "tidal", kTidalTokens },
        { L"soundcloud", L"SoundCloud", L"soundcloud", MediaKind::Music, "soundcloud", kSoundCloudTokens },
        { L"bandcamp", L"Bandcamp", L"bandcamp", MediaKind::Music, "bandcamp", kBandcampTokens },
        { L"mixcloud", L"Mixcloud", L"mixcloud", MediaKind::Music, "music", {} },
        { L"twitch", L"Twitch", L"twitch", MediaKind::Video, "twitch", {} },
        { L"jiosaavn", L"JioSaavn", L"jiosaavn", MediaKind::Music, "music", kJioSaavnTokens },
        { L"gaana", L"Gaana", L"gaana", MediaKind::Music, "music", kGaanaTokens },
        { L"wynk", L"Wynk Music", L"wynk", MediaKind::Music, "music", kWynkTokens },
        { L"pandora", L"Pandora", L"", MediaKind::Music, "music", kPandoraTokens },
        { L"qobuz", L"Qobuz", L"", MediaKind::Music, "music", kQobuzTokens },
        { L"audiomack", L"Audiomack", L"", MediaKind::Music, "music", kAudiomackTokens },
        { L"anghami", L"Anghami", L"", MediaKind::Music, "music", kAnghamiTokens },
        { L"kkbox", L"KKBOX", L"", MediaKind::Music, "music", kKkboxTokens },
        { L"yandex_music", L"Yandex Music", L"", MediaKind::Music, "music", kYandexMusicTokens },
        { L"netease_cloud_music", L"NetEase Cloud Music", L"", MediaKind::Music, "music", kNetEaseCloudMusicTokens },
        { L"qq_music", L"QQ Music", L"", MediaKind::Music, "music", kQqMusicTokens },
        { L"kugou", L"KuGou", L"", MediaKind::Music, "music", kKuGouTokens },
        { L"melon", L"Melon", L"", MediaKind::Music, "music", kMelonTokens },
        { L"siriusxm", L"SiriusXM", L"", MediaKind::Music, "music", kSiriusXmTokens },
        { L"idagio", L"IDAGIO", L"", MediaKind::Music, "music", kIdagioTokens },
        { L"cider", L"Cider", L"", MediaKind::Music, "music", kCiderTokens },
        { L"spotube", L"Spotube", L"", MediaKind::Music, "music", kSpotubeTokens },
        { L"plexamp", L"Plexamp", L"", MediaKind::Music, "music", kPlexampTokens },
        { L"roon", L"Roon", L"", MediaKind::Music, "music", kRoonTokens },
        { L"feishin", L"Feishin", L"", MediaKind::Music, "music", kFeishinTokens },
        { L"supersonic", L"Supersonic", L"", MediaKind::Music, "music", kSupersonicTokens },
        { L"sonixd", L"Sonixd", L"", MediaKind::Music, "music", kSonixdTokens },
        { L"finamp", L"Finamp", L"", MediaKind::Music, "music", kFinampTokens },
        { L"media_player", L"Media Player", L"", MediaKind::Music, "groove", kMediaPlayerTokens },
        { L"foobar2000", L"foobar2000", L"", MediaKind::Music, "foobar", kFoobarTokens },
        { L"musicbee", L"MusicBee", L"", MediaKind::Music, "musicbee", kMusicBeeTokens },
        { L"mediamonkey", L"MediaMonkey", L"", MediaKind::Music, "music", kMediaMonkeyTokens },
        { L"aimp", L"AIMP", L"", MediaKind::Music, "aimp", kAimpTokens },
        { L"winamp", L"Winamp", L"", MediaKind::Music, "music", kWinampTokens },
        { L"wacup", L"WACUP", L"", MediaKind::Music, "music", kWacupTokens },
        { L"strawberry", L"Strawberry", L"", MediaKind::Music, "music", kStrawberryTokens },
        { L"dopamine", L"Dopamine", L"", MediaKind::Music, "music", kDopamineTokens },
        { L"harmonoid", L"Harmonoid", L"", MediaKind::Music, "music", kHarmonoidTokens },
        { L"audacious", L"Audacious", L"", MediaKind::Music, "music", kAudaciousTokens },
        { L"tauon", L"Tauon", L"", MediaKind::Music, "music", kTauonTokens },
        { L"fooyin", L"fooyin", L"", MediaKind::Music, "music", kFooyinTokens },
        { L"vlc", L"VLC", L"", MediaKind::Music, "vlc", kVlcTokens },
    });

    struct BrowserSignature
    {
        std::wstring_view prefix;
        std::wstring_view displayName;
    };

    // Matched as a prefix of the normalized app id. Chromium browsers report short ids
    // ("Chrome", "MSEdge", "Brave"); Firefox reports a hash of its install folder, so the
    // well-known hashes are listed alongside the plain name. An unlisted browser falls
    // through to "discovered app", which is hidden until the user enables it.
    constexpr std::array<BrowserSignature, 14> kBrowsers{ {
        { L"chrome", L"Chrome" },
        { L"chromium", L"Chromium" },
        { L"msedge", L"Edge" },
        { L"microsoft.microsoftedge", L"Edge" },
        { L"firefox", L"Firefox" },
        { L"308046b0af4a39cb", L"Firefox" },
        { L"6f193ccc56814779", L"Firefox" },
        { L"e7cf176e110c211b", L"Firefox" },
        { L"brave", L"Brave" },
        { L"opera", L"Opera" },
        { L"vivaldi", L"Vivaldi" },
        { L"thebrowsercompany.arc", L"Arc" },
        { L"yandex", L"Yandex Browser" },
        { L"whale", L"Naver Whale" },
    } };

    bool StartsWith(std::wstring_view text, std::wstring_view prefix) noexcept
    {
        return text.size() >= prefix.size() && text.substr(0, prefix.size()) == prefix;
    }

    // "SpotifyAB.SpotifyMusic_zpdnekdrzrea0!Spotify" -> "Spotify";
    // "5319275A.WhatsAppDesktop_cv1g1gvanyjgm!App" -> "WhatsAppDesktop";
    // "C:\\Tools\\Foo Player.exe" -> "Foo Player".
    std::wstring FriendlyNameFromAppId(std::wstring_view appUserModelId)
    {
        std::wstring raw = lrp::TrimCopy(std::wstring(appUserModelId));
        if (raw.empty())
            return L"Unknown app";

        auto stripExe = [](std::wstring value)
        {
            if (value.size() > 4 && lrp::ToLowerCopy(value.substr(value.size() - 4)) == L".exe")
                value.resize(value.size() - 4);
            return value;
        };

        auto bang = raw.rfind(L'!');
        if (bang != std::wstring::npos)
        {
            auto appPart = raw.substr(bang + 1);
            auto lowerApp = lrp::ToLowerCopy(appPart);
            if (!appPart.empty() && lowerApp != L"app" && lowerApp.find(L'.') == std::wstring::npos)
                return appPart;

            // Fall back to the package family name without publisher hash or publisher prefix.
            auto family = raw.substr(0, bang);
            auto underscore = family.find(L'_');
            if (underscore != std::wstring::npos)
                family.resize(underscore);
            auto dot = family.rfind(L'.');
            if (dot != std::wstring::npos && dot + 1 < family.size())
                family = family.substr(dot + 1);
            return family.empty() ? std::wstring(L"Unknown app") : family;
        }

        auto slash = raw.find_last_of(L"\\/");
        if (slash != std::wstring::npos)
            raw = raw.substr(slash + 1);

        raw = stripExe(std::move(raw));
        auto lower = lrp::ToLowerCopy(raw);
        if (raw.empty() || lower == L"applicationframehost" || lower == L"wwahost")
            return L"Unknown app";

        return raw;
    }
}

namespace lrp::media
{
    std::span<const MediaCatalogEntry> MediaCatalog() noexcept
    {
        return kCatalog;
    }

    const MediaCatalogEntry* FindCatalogEntry(std::wstring_view key) noexcept
    {
        for (const auto& entry : kCatalog)
        {
            if (entry.key == key)
                return &entry;
        }
        return nullptr;
    }

    const MediaCatalogEntry* FindCatalogEntryForSite(std::wstring_view siteKey)
    {
        if (siteKey.empty())
            return nullptr;

        auto lower = ToLowerCopy(std::wstring(siteKey));
        for (const auto& entry : kCatalog)
        {
            if (!entry.extensionSiteKey.empty() && entry.extensionSiteKey == lower)
                return &entry;
        }
        return nullptr;
    }

    std::wstring NormalizeAppUserModelId(std::wstring_view appUserModelId)
    {
        auto normalized = ToLowerCopy(TrimCopy(std::wstring(appUserModelId)));

        // Packaged ids ("Family_hash!App") are already stable identifiers; executable
        // paths are reduced to the file name so moving an install does not change the id.
        if (normalized.find(L'!') == std::wstring::npos)
        {
            auto slash = normalized.find_last_of(L"\\/");
            if (slash != std::wstring::npos)
                normalized = normalized.substr(slash + 1);

            if (normalized.size() > 4 && normalized.compare(normalized.size() - 4, 4, L".exe") == 0)
                normalized.resize(normalized.size() - 4);
        }

        if (normalized.size() > kMaxNormalizedAppIdLength)
            normalized.resize(kMaxNormalizedAppIdLength);

        return normalized;
    }

    MediaSourceIdentity IdentifyMediaSource(std::wstring_view appUserModelId)
    {
        MediaSourceIdentity identity;
        identity.appUserModelId = std::wstring(appUserModelId);
        identity.normalizedAppId = NormalizeAppUserModelId(appUserModelId);

        if (identity.normalizedAppId.empty())
        {
            identity.displayName = L"Unknown app";
            return identity;
        }

        for (const auto& browser : kBrowsers)
        {
            if (StartsWith(identity.normalizedAppId, browser.prefix))
            {
                identity.isBrowser = true;
                identity.displayName = std::wstring(browser.displayName);
                return identity;
            }
        }

        for (const auto& entry : kCatalog)
        {
            for (auto token : entry.appIdTokens)
            {
                if (identity.normalizedAppId.find(token) != std::wstring::npos)
                {
                    identity.catalogEntry = &entry;
                    identity.sourceKey = std::wstring(entry.key);
                    identity.displayName = std::wstring(entry.displayName);
                    return identity;
                }
            }
        }

        identity.sourceKey = std::wstring(kDiscoveredSourceKeyPrefix) + identity.normalizedAppId;
        identity.displayName = FriendlyNameFromAppId(appUserModelId);
        return identity;
    }

    std::string AssetKeyForSource(std::wstring_view sourceKey)
    {
        if (auto entry = FindCatalogEntry(sourceKey))
            return std::string(entry->assetKey);
        return "music";
    }
}
