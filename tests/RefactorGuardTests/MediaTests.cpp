#include "MediaTests.h"

#include "TestHarness.h"

#include "media/BrowserHintMerger.h"
#include "media/BrowserHintParser.h"
#include "media/BrowserHintStore.h"
#include "media/MediaLaneController.h"
#include "media/MediaPrivacyFilter.h"
#include "media/MediaSessionArbiter.h"
#include "media/MediaSourceCatalog.h"
#include "media/MediaSourcePolicy.h"
#include "settings/SettingsJsonCodec.h"

#include <chrono>
#include <set>
#include <string>
#include <vector>

namespace
{
    using namespace std::chrono_literals;
    using lrp::media::BrowserHint;
    using lrp::media::BrowserHintMessage;
    using lrp::media::BrowserHintSnapshot;
    using lrp::media::BrowserHintStore;
    using lrp::media::MediaDecision;
    using lrp::media::MediaSessionSnapshot;
    using lrp::media::MediaSourcePreferences;
    using lrp::media::MediaVerdict;
    using lrp::media::MergeClock;
    using lrp::media::MergeMode;
    using lrp::media::PrivacyFilterOptions;
    using lrp::media::PrivacyVerdict;
    using lrp::media::SourceVerdict;
    using lrp::tests::Expect;
    using lrp::tests::ExpectEqual;

    // Fixed reference instants keep the decision rules deterministic.
    const auto kSteadyBase = std::chrono::steady_clock::time_point{} + 10'000s;
    const auto kSystemBase = std::chrono::system_clock::time_point{} + 1'700'000'000s;

    MergeClock ClockAt(std::chrono::seconds offset)
    {
        return { kSteadyBase + offset, kSystemBase + offset };
    }

    std::string HintJson(const std::string& dataFields)
    {
        return "{\"schemaVersion\":1,\"kind\":\"hint\",\"source\":\"lrp-browser-extension\",\"data\":{" + dataFields + "}}";
    }

    BrowserHint MakeHint(std::wstring title, std::wstring artist, std::wstring siteKey, std::wstring service)
    {
        BrowserHint hint;
        hint.title = std::move(title);
        hint.artist = std::move(artist);
        hint.siteKey = std::move(siteKey);
        hint.service = std::move(service);
        hint.pageHost = L"www.example.com";
        hint.isPlaying = true;
        hint.positionSeconds = 30;
        hint.durationSeconds = 200;
        hint.confidence = 96;
        hint.rule = L"test-rule";
        hint.sequence = 1;
        return hint;
    }

    // Snapshot with a hint received `age` before the clock instant used by the test.
    BrowserHintSnapshot SnapshotWithHint(BrowserHint hint, const MergeClock& clock, std::chrono::seconds age = 1s)
    {
        BrowserHintStore store;
        BrowserHintMessage message;
        message.hint = std::move(hint);
        store.Accept(std::move(message), clock.steadyNow - age);
        return store.Snapshot(clock.steadyNow);
    }

    // A session exactly as MediaDetector would report it for `appUserModelId`.
    MediaSessionSnapshot MakeSession(
        std::wstring title,
        std::wstring artist,
        std::wstring appUserModelId,
        bool isPlaying = true,
        bool isWindowsCurrent = false,
        uint64_t lastChangeOrder = 1)
    {
        const auto identity = lrp::media::IdentifyMediaSource(appUserModelId);
        MediaSessionSnapshot session;
        session.info.title = std::move(title);
        session.info.artist = std::move(artist);
        session.info.sourceName = identity.appUserModelId;
        session.info.sourceKey = identity.sourceKey;
        session.info.sourceDisplayName = identity.displayName;
        session.info.browserSession = identity.isBrowser;
        session.info.isPlaying = isPlaying;
        session.info.position = 30s;
        session.info.duration = 200s;
        session.info.startTime = kSystemBase - 30s;
        session.isWindowsCurrent = isWindowsCurrent;
        session.lastChangeOrder = lastChangeOrder;
        return session;
    }

    MediaDecision Decide(
        const std::vector<MediaSessionSnapshot>& sessions,
        const MediaSourcePreferences& sources = {},
        const BrowserHintSnapshot& hints = {},
        const PrivacyFilterOptions& privacy = {},
        MergeClock clock = ClockAt(0s))
    {
        return lrp::media::DecideMedia({ sessions, sources, hints, privacy, clock });
    }

    // --- Browser hint parsing and storage ---------------------------------------------

    void TestBrowserHintParserAcceptsValidHint()
    {
        BrowserHintMessage message;
        std::wstring error;
        const auto ok = lrp::media::TryParseBrowserHintPayload(
            HintJson("\"service\":\"YouTube\",\"siteKey\":\"youtube\",\"title\":\"Song\",\"artist\":\"Band\","
                     "\"isPlaying\":true,\"positionSeconds\":12.9,\"durationSeconds\":180,\"confidence\":97,\"sequence\":5"),
            message,
            error);

        Expect(ok, "Parser should accept a well-formed hint.");
        Expect(!message.isClear, "Hint payload should not be treated as clear.");
        ExpectEqual(message.hint.service, std::wstring(L"YouTube"), "Parser should read service.");
        ExpectEqual(message.hint.siteKey, std::wstring(L"youtube"), "Parser should read siteKey.");
        ExpectEqual(message.hint.title, std::wstring(L"Song"), "Parser should read title.");
        ExpectEqual(message.hint.positionSeconds, 12, "Parser should truncate fractional seconds.");
        ExpectEqual(message.hint.durationSeconds, 180, "Parser should read duration.");
        ExpectEqual(message.hint.confidence, 97, "Parser should read confidence.");
        ExpectEqual(message.hint.sequence, int64_t(5), "Parser should read sequence.");
        Expect(message.hint.isPlaying, "Parser should read isPlaying.");
    }

    void TestBrowserHintParserRejectsBadPayloads()
    {
        auto reject = [](const std::string& body, const std::wstring& expectedError, const char* message)
        {
            BrowserHintMessage parsed;
            std::wstring error;
            Expect(!lrp::media::TryParseBrowserHintPayload(body, parsed, error), message);
            ExpectEqual(error, expectedError, message);
        };

        reject("not json", L"invalid-json", "Parser should reject non-JSON.");
        reject("{\"kind\":\"hint\",\"source\":\"someone-else\",\"data\":{\"service\":\"x\"}}", L"invalid-source",
            "Parser should reject foreign sources.");
        reject("{\"schemaVersion\":2,\"kind\":\"hint\",\"data\":{\"service\":\"x\"}}", L"unsupported-schema-version",
            "Parser should reject future schema versions.");
        reject("{\"schemaVersion\":\"1\",\"kind\":\"hint\",\"data\":{\"service\":\"x\"}}", L"unsupported-schema-version",
            "Parser should reject a non-numeric schema version.");
        reject("{\"kind\":\"other\"}", L"invalid-kind", "Parser should reject unknown kinds.");
        reject("{\"kind\":\"hint\"}", L"missing-data", "Parser should require data.");
        reject(HintJson("\"title\":\"x\""), L"missing-service", "Parser should require service.");
        reject(HintJson("\"service\":\"x\",\"title\":42"), L"invalid-title",
            "Parser should reject a wrongly typed string field instead of throwing.");
        reject(HintJson("\"service\":\"x\",\"isPlaying\":\"yes\""), L"invalid-isPlaying",
            "Parser should reject a wrongly typed boolean field.");
        reject(HintJson("\"service\":\"x\",\"positionSeconds\":999999999"), L"invalid-position",
            "Parser should reject out-of-range positions.");
        reject(HintJson("\"service\":\"x\",\"durationSeconds\":-1"), L"invalid-duration",
            "Parser should reject negative durations.");
        reject(HintJson("\"service\":\"x\",\"confidence\":5000"), L"invalid-confidence",
            "Parser should reject out-of-range confidence.");
    }

    void TestBrowserHintParserClearAndCaps()
    {
        BrowserHintMessage message;
        std::wstring error;
        Expect(lrp::media::TryParseBrowserHintPayload("{\"kind\":\"clear\",\"source\":\"lrp-browser-extension\"}", message, error),
            "Parser should accept clear payloads.");
        Expect(message.isClear, "Clear payload should be flagged.");

        const std::string longTitle(400, 'a');
        Expect(lrp::media::TryParseBrowserHintPayload(HintJson("\"service\":\"x\",\"title\":\"" + longTitle + "\""), message, error),
            "Parser should accept long titles.");
        ExpectEqual(message.hint.title.size(), size_t(256), "Parser should cap titles at 256 characters.");
    }

    void TestBrowserHintStoreFreshnessAndSequence()
    {
        BrowserHintStore store;
        const auto t0 = kSteadyBase;

        auto initial = store.Snapshot(t0);
        Expect(!initial.extensionSeen && !initial.extensionConnected && !initial.hasFreshHint,
            "Empty store should report nothing.");

        BrowserHintMessage message;
        message.hint = MakeHint(L"Song", L"Band", L"youtube", L"YouTube");
        message.hint.sequence = 3;
        ExpectEqual(store.Accept(message, t0), BrowserHintStore::AcceptResult::Updated, "First hint should update.");

        auto fresh = store.Snapshot(t0 + 2s);
        Expect(fresh.extensionConnected && fresh.hasFreshHint && fresh.FreshHint().has_value(), "Hint should be fresh.");
        ExpectEqual(fresh.lastAcceptedSequence, int64_t(3), "Sequence should be tracked.");

        ExpectEqual(store.Accept(message, t0 + 3s), BrowserHintStore::AcceptResult::Refreshed,
            "Identical resend should only refresh.");
        Expect(store.Snapshot(t0 + 27s).hasFreshHint, "Refresh should extend freshness from the resend time.");

        auto changed = message;
        changed.hint.title = L"Other Song";
        ExpectEqual(store.Accept(changed, t0 + 4s), BrowserHintStore::AcceptResult::Updated,
            "Changed content with the same sequence should update (script reloads reset sequences).");

        auto stale = store.Snapshot(t0 + 4s + BrowserHintStore::kHintFreshWindow + 1s);
        Expect(!stale.hasFreshHint && !stale.FreshHint().has_value(), "Old hints should not be fresh.");
        Expect(stale.extensionConnected, "Extension should still count as connected inside 45 s.");

        auto gone = store.Snapshot(t0 + 4s + BrowserHintStore::kExtensionConnectedWindow + 1s);
        Expect(!gone.extensionConnected && gone.extensionSeen, "Extension should time out after 45 s.");

        BrowserHintMessage clear;
        clear.isClear = true;
        ExpectEqual(store.Accept(clear, t0 + 5s), BrowserHintStore::AcceptResult::Updated, "Clear should update.");
        auto cleared = store.Snapshot(t0 + 5s);
        Expect(cleared.extensionConnected && !cleared.hasFreshHint, "Clear should drop the hint but keep the connection.");
        ExpectEqual(cleared.lastAcceptedSequence, int64_t(-1), "Clear should reset the sequence.");

        store.Reset();
        Expect(!store.Snapshot(t0 + 5s).extensionSeen, "Reset should forget the extension.");
    }

    // --- Source catalog and policy -----------------------------------------------------

    void TestMediaSourceIdentity()
    {
        auto spotify = lrp::media::IdentifyMediaSource(L"Spotify.exe");
        Expect(spotify.catalogEntry && spotify.sourceKey == L"spotify", "Spotify desktop maps to the catalog.");
        ExpectEqual(spotify.displayName, std::wstring(L"Spotify"), "Catalog display name is used.");

        auto storeSpotify = lrp::media::IdentifyMediaSource(L"SpotifyAB.SpotifyMusic_zpdnekdrzrea0!Spotify");
        ExpectEqual(storeSpotify.sourceKey, std::wstring(L"spotify"), "Packaged Spotify maps to the same catalog entry.");

        auto ytm = lrp::media::IdentifyMediaSource(L"com.github.th-ch.youtube-music");
        ExpectEqual(ytm.sourceKey, std::wstring(L"youtube_music"), "YouTube Music desktop is not mistaken for YouTube.");

        auto mediaPlayer = lrp::media::IdentifyMediaSource(L"Microsoft.ZuneMusic_8wekyb3d8bbwe!Microsoft.ZuneMusic");
        ExpectEqual(mediaPlayer.sourceKey, std::wstring(L"media_player"), "Windows Media Player maps to the catalog.");

        for (const auto* browserId : { L"Chrome", L"MSEdge", L"Brave", L"308046B0AF4A39CB", L"C:\\Program Files\\Opera\\opera.exe" })
        {
            auto browser = lrp::media::IdentifyMediaSource(browserId);
            Expect(browser.isBrowser, "Known browsers are detected by app id.");
            Expect(browser.sourceKey.empty() && !browser.catalogEntry, "Browsers are never a source on their own.");
        }

        auto custom = lrp::media::IdentifyMediaSource(L"C:\\Tools\\Foo Player\\FooPlayer.EXE");
        ExpectEqual(custom.sourceKey, std::wstring(L"app:fooplayer"), "Unknown apps get a stable discovered key.");
        ExpectEqual(custom.displayName, std::wstring(L"FooPlayer"), "Unknown apps get a readable name.");

        auto packaged = lrp::media::IdentifyMediaSource(L"5319275A.WhatsAppDesktop_cv1g1gvanyjgm!App");
        ExpectEqual(packaged.displayName, std::wstring(L"WhatsAppDesktop"), "Packaged '!App' ids fall back to the family name.");

        auto empty = lrp::media::IdentifyMediaSource(L"");
        Expect(empty.sourceKey.empty() && !empty.isBrowser, "Empty app ids have no source key.");

        ExpectEqual(lrp::media::AssetKeyForSource(L"youtube_music"), std::string("youtubemusic"), "Catalog asset keys are used.");
        ExpectEqual(lrp::media::AssetKeyForSource(L"app:fooplayer"), std::string("music"), "Unknown sources use the generic asset.");
        Expect(lrp::media::FindCatalogEntryForSite(L"YOUTUBE") != nullptr, "Site keys are matched case-insensitively.");
        Expect(lrp::media::FindCatalogEntryForSite(L"netflix") == nullptr, "Unsupported sites are not in the catalog.");
    }

    void TestMediaCatalogCoverage()
    {
        struct Case
        {
            const wchar_t* appId;
            const wchar_t* expectedKey;
        };

        // Real app ids reported by these players; installed web apps (PWAs) included.
        const Case cases[] = {
            { L"music.youtube.com-5929F88E_vezhnr0wkvrcy!App", L"youtube_music" },
            { L"electron.app.YouTube Music", L"youtube_music" },
            { L"com.squirrel.youtube_music_desktop_app.youtube-music-desktop-app", L"youtube_music" },
            { L"www.youtube.com-54E21B02_pd8mbgmqs65xy!App", L"youtube" },
            { L"YouTube.exe", L"youtube" },
            { L"music.amazon.com-A4232AAE_pwn81ww419gp8!App", L"amazon_music" },
            { L"Amazon.Music", L"amazon_music" },
            { L"music.apple.com-A5F611C_7vh1tm7h3g5s0!App", L"apple_music" },
            { L"electron.app.Bandcamp", L"bandcamp" },
            { L"PandoraMediaInc.29680B314EFC2_n619g4d5j0fnw!App", L"pandora" },
            { L"com.squirrel.Qobuz.Qobuz", L"qobuz" },
            { L"Audiomack.exe", L"audiomack" },
            { L"com.squirrel.anghami.Anghami", L"anghami" },
            { L"com.kkbox.electron-app", L"kkbox" },
            { L"A025C540.Yandex.Music_vfvw9svesycw6!App", L"yandex_music" },
            { L"ru.yandex.desktop.music", L"yandex_music" },
            { L"C:\\Apps\\\u042f\u043d\u0434\u0435\u043a\u0441 \u041c\u0443\u0437\u044b\u043a\u0430.exe", L"yandex_music" },
            { L"cloudmusic.exe", L"netease_cloud_music" },
            { L"QQMusic.exe", L"qq_music" },
            { L"KuGou.exe", L"kugou" },
            { L"com.kakaoent.melon.player", L"melon" },
            { L"electron.app.SiriusXM", L"siriusxm" },
            { L"IDAGIO.exe", L"idagio" },
            { L"CiderCollective.Cider_a6qxe093bx5xj!App", L"cider" },
            { L"spotube.exe", L"spotube" },
            { L"tv.plex.plexamp", L"plexamp" },
            { L"Roon.exe", L"roon" },
            { L"org.jeffvli.feishin", L"feishin" },
            { L"Supersonic.exe", L"supersonic" },
            { L"Sonixd.exe", L"sonixd" },
            { L"Finamp.exe", L"finamp" },
            { L"MediaMonkey.exe", L"mediamonkey" },
            { L"wacup.exe", L"wacup" },
            { L"strawberry.exe", L"strawberry" },
            { L"com.digimezzo.dopamine", L"dopamine" },
            { L"harmonoid.exe", L"harmonoid" },
            { L"audacious.exe", L"audacious" },
            { L"Tauon Music Box.exe", L"tauon" },
            { L"fooyin.exe", L"fooyin" },
            { L"VideoLAN.VLC_paz6r1rewnh0a!App", L"vlc" },
        };
        for (const auto& testCase : cases)
        {
            auto identity = lrp::media::IdentifyMediaSource(testCase.appId);
            ExpectEqual(identity.sourceKey, std::wstring(testCase.expectedKey), "Known player app ids map to their catalog entry.");
        }

        // Messengers, video services and the Yandex browser are deliberately not catalog sources.
        for (const auto* appId : { L"Telegram.TelegramDesktop", L"4DF9E0F8.Netflix_mcm4njqhnhss8!Netflix.App", L"mpc-hc64.exe" })
        {
            auto identity = lrp::media::IdentifyMediaSource(appId);
            Expect(!identity.catalogEntry && !identity.isBrowser, "Non-music apps stay discovered apps.");
        }
        Expect(lrp::media::IdentifyMediaSource(L"Yandex").isBrowser, "Yandex Music tokens do not swallow the Yandex browser.");

        std::set<std::wstring_view> keys;
        for (const auto& entry : lrp::media::MediaCatalog())
        {
            Expect(!entry.key.empty() && !entry.displayName.empty(), "Catalog entries have a key and a name.");
            Expect(keys.insert(entry.key).second, "Catalog keys are unique.");
            Expect(!entry.appIdTokens.empty() || !entry.extensionSiteKey.empty(),
                "Every catalog entry is reachable from a desktop app or a website.");
        }
    }

    void TestMediaSourcePolicy()
    {
        MediaSourcePreferences preferences;
        Expect(lrp::media::IsCatalogSourceEnabled(preferences, L"spotify"), "Catalog sources default to enabled.");

        lrp::media::SetCatalogSourceEnabled(preferences, L"spotify", false);
        Expect(!lrp::media::IsCatalogSourceEnabled(preferences, L"spotify"), "Catalog sources can be disabled.");
        lrp::media::SetCatalogSourceEnabled(preferences, L"spotify", true);
        Expect(preferences.catalogEnabled.empty(), "Re-enabling removes the override instead of storing the default.");
        lrp::media::SetCatalogSourceEnabled(preferences, L"not-a-source", false);
        Expect(preferences.catalogEnabled.empty(), "Unknown catalog keys are ignored.");

        auto foo = lrp::media::IdentifyMediaSource(L"FooPlayer.exe");
        ExpectEqual(lrp::media::EvaluateDesktopSource(preferences, foo), SourceVerdict::DiscoveredDisabled,
            "Unknown apps are hidden before discovery.");
        Expect(lrp::media::RecordDiscoveredSource(preferences, foo, 50), "First sighting records the app.");
        Expect(!lrp::media::RecordDiscoveredSource(preferences, foo, 60), "Second sighting is a no-op.");
        ExpectEqual(lrp::media::EvaluateDesktopSource(preferences, foo), SourceVerdict::DiscoveredDisabled,
            "Discovered apps stay hidden until enabled.");
        Expect(lrp::media::SetDiscoveredSourceEnabled(preferences, foo.sourceKey, true), "Discovered apps can be enabled.");
        ExpectEqual(lrp::media::EvaluateDesktopSource(preferences, foo), SourceVerdict::Allowed, "Enabled discovered apps are allowed.");

        Expect(!lrp::media::RecordDiscoveredSource(preferences, lrp::media::IdentifyMediaSource(L"Chrome"), 70),
            "Browsers are never discovered.");
        Expect(!lrp::media::RecordDiscoveredSource(preferences, lrp::media::IdentifyMediaSource(L"Spotify.exe"), 70),
            "Catalog apps are never discovered.");

        Expect(lrp::media::ForgetDiscoveredSource(preferences, foo.sourceKey), "Discovered apps can be forgotten.");
        Expect(lrp::media::FindDiscoveredSource(preferences, foo.sourceKey) == nullptr, "Forgotten apps are gone.");

        ExpectEqual(lrp::media::EvaluateBrowserSite(preferences, L"youtube"), SourceVerdict::Allowed, "Supported sites are allowed.");
        lrp::media::SetCatalogSourceEnabled(preferences, L"youtube", false);
        ExpectEqual(lrp::media::EvaluateBrowserSite(preferences, L"youtube"), SourceVerdict::BrowserSiteDisabled,
            "Disabled sites are rejected.");
        ExpectEqual(lrp::media::EvaluateBrowserSite(preferences, L"netflix"), SourceVerdict::BrowserSiteUnknown,
            "Unsupported sites are rejected.");
    }

    void TestMediaSourcePolicyCapAndSanitize()
    {
        MediaSourcePreferences preferences;
        auto enabledFirst = lrp::media::IdentifyMediaSource(L"Keeper.exe");
        lrp::media::RecordDiscoveredSource(preferences, enabledFirst, 1);
        lrp::media::SetDiscoveredSourceEnabled(preferences, enabledFirst.sourceKey, true);

        for (int index = 0; index < 60; ++index)
            lrp::media::RecordDiscoveredSource(preferences, lrp::media::IdentifyMediaSource(L"App" + std::to_wstring(index) + L".exe"), 10 + index);

        ExpectEqual(preferences.discovered.size(), lrp::media::kMaxDiscoveredSources, "Discovered list is capped.");
        Expect(lrp::media::FindDiscoveredSource(preferences, enabledFirst.sourceKey) != nullptr, "Enabled entries are never evicted.");
        Expect(lrp::media::FindDiscoveredSource(preferences, L"app:app0") == nullptr, "The oldest disabled entry is evicted first.");
        Expect(lrp::media::FindDiscoveredSource(preferences, L"app:app59") != nullptr, "The newest entry is kept.");

        MediaSourcePreferences dirty;
        dirty.catalogEnabled[L"spotify"] = false;
        dirty.catalogEnabled[L"youtube"] = true;
        dirty.catalogEnabled[L"bogus"] = false;
        dirty.discovered.push_back({ L"app:whatever", L"Fake Spotify", L"Spotify.exe", true, 1 });
        dirty.discovered.push_back({ L"spotify", L"Chrome", L"Chrome", true, 1 });
        dirty.discovered.push_back({ L"x", L"", L"Real.exe", true, -5 });
        dirty.discovered.push_back({ L"y", L"Dup", L"real.exe", false, 2 });
        dirty.discovered.push_back({ L"z", L"Huge", std::wstring(400, L'a'), false, 3 });
        lrp::media::SanitizeMediaSourcePreferences(dirty);

        ExpectEqual(dirty.catalogEnabled.size(), size_t(1), "Only explicit 'off' overrides for known keys survive.");
        Expect(!dirty.catalogEnabled.at(L"spotify"), "The valid override is kept.");
        ExpectEqual(dirty.discovered.size(), size_t(1), "Catalog apps, browsers, duplicates and oversized ids are dropped.");
        ExpectEqual(dirty.discovered.front().key, std::wstring(L"app:real"), "Keys are re-derived from the app id.");
        ExpectEqual(dirty.discovered.front().displayName, std::wstring(L"Real"), "Missing names are filled in.");
        ExpectEqual(dirty.discovered.front().firstSeenUnixSeconds, int64_t(0), "Negative timestamps are clamped.");
    }

    // --- Arbitration ------------------------------------------------------------------

    void TestArbiterShowsAllowedDesktopSource()
    {
        auto decision = Decide({ MakeSession(L"Track", L"Artist", L"Spotify.exe") });
        ExpectEqual(decision.verdict, MediaVerdict::Shown, "Enabled catalog apps are shown.");
        ExpectEqual(decision.mode, MergeMode::DetectorOnly, "Desktop media is shown as reported.");
        Expect(decision.media && decision.media->title == L"Track", "The session's media is published.");

        MediaSourcePreferences off;
        lrp::media::SetCatalogSourceEnabled(off, L"spotify", false);
        auto hidden = Decide({ MakeSession(L"Track", L"Artist", L"Spotify.exe") }, off);
        Expect(!hidden.media, "Disabled sources are not published.");
        ExpectEqual(hidden.verdict, MediaVerdict::SourceDisabled, "The verdict names the reason.");
        ExpectEqual(hidden.subject, std::wstring(L"Spotify"), "The verdict names the source.");

        auto unknown = Decide({ MakeSession(L"Clip", L"", L"FooPlayer.exe") });
        Expect(!unknown.media, "Unknown apps are hidden.");
        ExpectEqual(unknown.verdict, MediaVerdict::SourceNotEnabled, "Unknown apps await enabling.");

        auto nothing = Decide({ MakeSession(L"", L"", L"Spotify.exe") });
        ExpectEqual(nothing.verdict, MediaVerdict::NoSessions, "Sessions without a title count as nothing playing.");
    }

    void TestArbiterBrowserNeedsMatchingHint()
    {
        const auto clock = ClockAt(0s);
        auto randomTab = MakeSession(L"Some random page", L"", L"Chrome");

        auto noHint = Decide({ randomTab });
        Expect(!noHint.media, "Browser media without a hint is hidden.");
        ExpectEqual(noHint.verdict, MediaVerdict::BrowserNeedsHint, "The verdict says the extension has not confirmed it.");
        ExpectEqual(noHint.subject, std::wstring(L"Chrome"), "The browser is named.");

        auto youtubeTab = MakeSession(L"Song (Official Video)", L"", L"Chrome");
        auto hints = SnapshotWithHint(MakeHint(L"Song", L"Band", L"youtube", L"YouTube"), clock);
        auto shown = Decide({ youtubeTab }, {}, hints, {}, clock);
        ExpectEqual(shown.verdict, MediaVerdict::Shown, "Extension-confirmed sites are shown.");
        ExpectEqual(shown.mode, MergeMode::ExtensionApplied, "The hint is merged into the session.");
        ExpectEqual(shown.media->title, std::wstring(L"Song"), "The hint title wins.");
        ExpectEqual(shown.media->sourceKey, std::wstring(L"youtube"), "The site becomes the source.");
        ExpectEqual(shown.media->sourceDisplayName, std::wstring(L"YouTube"), "The catalog name is shown.");

        MediaSourcePreferences noYouTube;
        lrp::media::SetCatalogSourceEnabled(noYouTube, L"youtube", false);
        auto disabled = Decide({ youtubeTab }, noYouTube, hints, {}, clock);
        Expect(!disabled.media, "Disabled sites are hidden even with a hint.");
        ExpectEqual(disabled.verdict, MediaVerdict::BrowserSiteDisabled, "The verdict names the disabled site.");
        ExpectEqual(disabled.subject, std::wstring(L"YouTube"), "The site is named.");

        auto unsupported = Decide({ youtubeTab }, {}, SnapshotWithHint(MakeHint(L"Song", L"Band", L"netflix", L"Netflix"), clock), {}, clock);
        Expect(!unsupported.media, "Unsupported sites are hidden.");
        ExpectEqual(unsupported.verdict, MediaVerdict::BrowserSiteUnknown, "The verdict says the site is unsupported.");
    }

    void TestArbiterBindsHintToOneBrowserSession()
    {
        const auto clock = ClockAt(0s);
        // Two Chrome tabs: the hint matches the second strictly; the first must stay hidden.
        auto other = MakeSession(L"Unrelated stream", L"", L"Chrome", true, true, 5);
        auto music = MakeSession(L"Song", L"Band", L"Chrome", false, false, 1);
        auto hint = MakeHint(L"Song", L"Band", L"youtube_music", L"YouTube Music");
        hint.isPlaying = false;
        auto decision = Decide({ other, music }, {}, SnapshotWithHint(hint, clock), {}, clock);
        ExpectEqual(decision.verdict, MediaVerdict::Shown, "The strictly matching tab is shown.");
        ExpectEqual(decision.media->title, std::wstring(L"Song"), "The confirmed tab wins over the unconfirmed playing tab.");

        // With two tabs and no strict match, weak rules must not guess.
        auto loose = MakeHint(L"Totally different", L"", L"youtube", L"YouTube");
        auto ambiguous = Decide({ other, MakeSession(L"Another page", L"", L"MSEdge") }, {}, SnapshotWithHint(loose, clock), {}, clock);
        Expect(!ambiguous.media, "An ambiguous hint binds to nothing.");

        // A single tab may use the weaker rules (fresh, confident, known site).
        auto single = Decide({ MakeSession(L"Watch page", L"", L"Chrome") }, {}, SnapshotWithHint(loose, clock), {}, clock);
        ExpectEqual(single.verdict, MediaVerdict::Shown, "A lone tab accepts a fresh confident hint.");
        ExpectEqual(single.media->title, std::wstring(L"Totally different"), "The hint describes the lone tab.");
    }

    void TestArbiterSynthesizesFromHintWithoutBrowserSession()
    {
        const auto clock = ClockAt(0s);
        auto hints = SnapshotWithHint(MakeHint(L"Song", L"Band", L"soundcloud", L"SoundCloud"), clock);
        auto decision = Decide({}, {}, hints, {}, clock);
        ExpectEqual(decision.mode, MergeMode::ExtensionSynthesized, "A hint alone can describe media.");
        ExpectEqual(decision.media->sourceKey, std::wstring(L"soundcloud"), "The synthesized media is attributed to the site.");

        auto withTab = Decide({ MakeSession(L"Something else entirely", L"", L"Chrome", true, false, 1),
                                MakeSession(L"Other", L"", L"MSEdge", true, false, 1) }, {}, hints, {}, clock);
        Expect(!withTab.media, "No synthesis while unconfirmed browser sessions exist.");
    }

    void TestArbiterPrefersPlayingThenCurrentThenRecent()
    {
        MediaSourcePreferences preferences;

        auto pausedCurrent = MakeSession(L"Paused", L"", L"Spotify.exe", false, true, 9);
        auto playing = MakeSession(L"Playing", L"", L"foobar2000.exe", true, false, 1);
        ExpectEqual(Decide({ pausedCurrent, playing }).media->title, std::wstring(L"Playing"), "Playing beats paused.");

        auto playingCurrent = MakeSession(L"Current", L"", L"Spotify.exe", true, true, 1);
        auto playingRecent = MakeSession(L"Recent", L"", L"foobar2000.exe", true, false, 9);
        ExpectEqual(Decide({ playingRecent, playingCurrent }).media->title, std::wstring(L"Current"), "Windows' current session breaks ties.");

        auto older = MakeSession(L"Older", L"", L"Spotify.exe", true, false, 1);
        auto newer = MakeSession(L"Newer", L"", L"foobar2000.exe", true, false, 2);
        ExpectEqual(Decide({ older, newer }).media->title, std::wstring(L"Newer"), "The most recent change wins otherwise.");

        // A disabled source never masks an allowed one.
        lrp::media::SetCatalogSourceEnabled(preferences, L"spotify", false);
        auto blockedPlaying = MakeSession(L"Blocked", L"", L"Spotify.exe", true, true, 9);
        auto allowedPaused = MakeSession(L"Allowed", L"", L"foobar2000.exe", false, false, 1);
        auto decision = Decide({ blockedPlaying, allowedPaused }, preferences);
        ExpectEqual(decision.media->title, std::wstring(L"Allowed"), "Allowed media is shown even if a hidden one is playing.");
    }

    void TestArbiterPrivacyLayer()
    {
        PrivacyFilterOptions privacy;
        privacy.blockedTerms = { L"podcast" };

        auto podcast = MakeSession(L"Daily Podcast #12", L"Host", L"Spotify.exe", true, true, 2);
        auto song = MakeSession(L"Song", L"Band", L"foobar2000.exe", false, false, 1);
        auto decision = Decide({ podcast, song }, {}, {}, privacy);
        ExpectEqual(decision.media->title, std::wstring(L"Song"), "Blocked content is skipped in favour of allowed content.");

        auto only = Decide({ podcast }, {}, {}, privacy);
        Expect(!only.media, "Blocked content is never shown.");
        ExpectEqual(only.verdict, MediaVerdict::HiddenByPrivacy, "The verdict reports the privacy layer.");
        ExpectEqual(only.privacy, PrivacyVerdict::BlockedTerm, "The rule is reported.");

        auto nsfw = Decide({ MakeSession(L"nsfw clip", L"", L"Spotify.exe") });
        ExpectEqual(nsfw.privacy, PrivacyVerdict::SensitiveKeyword, "The keyword filter is on by default.");
        PrivacyFilterOptions relaxed;
        relaxed.sensitiveKeywordFilter = false;
        ExpectEqual(Decide({ MakeSession(L"nsfw clip", L"", L"Spotify.exe") }, {}, {}, relaxed).verdict, MediaVerdict::Shown,
            "The keyword filter can be turned off.");

        MediaSourcePreferences whatsappEnabled;
        auto whatsapp = lrp::media::IdentifyMediaSource(L"5319275A.WhatsAppDesktop_cv1g1gvanyjgm!App");
        lrp::media::RecordDiscoveredSource(whatsappEnabled, whatsapp, 1);
        lrp::media::SetDiscoveredSourceEnabled(whatsappEnabled, whatsapp.sourceKey, true);
        auto voiceNote = Decide({ MakeSession(L"Voice message", L"", L"5319275A.WhatsAppDesktop_cv1g1gvanyjgm!App") }, whatsappEnabled);
        ExpectEqual(voiceNote.privacy, PrivacyVerdict::MessengerBlocked, "Messaging apps stay blocked even when enabled.");

        Expect(!lrp::media::DescribeMediaDecision(only).empty(), "Hidden decisions have a description.");
    }

    // --- Lane controller --------------------------------------------------------------

    void TestMediaLaneController()
    {
        BrowserHintStore store;
        lrp::media::MediaLaneController lane(store, []() { return ClockAt(0s); });

        std::vector<MediaDecision> decisions;
        std::vector<MediaSourcePreferences> persisted;
        lane.SetDecisionCallback([&](const MediaDecision& decision) { decisions.push_back(decision); });
        lane.SetPreferencesChangedCallback([&](const MediaSourcePreferences& preferences) { persisted.push_back(preferences); });

        lrp::media::MediaSessionUpdate first;
        first.sequence = 2;
        first.sessions = { MakeSession(L"Clip", L"", L"FooPlayer.exe") };
        lane.UpdateSessions(first);
        ExpectEqual(decisions.size(), size_t(1), "Each update produces a decision.");
        Expect(!decisions.back().media, "Newly discovered apps are hidden.");
        ExpectEqual(persisted.size(), size_t(1), "Discovery is reported for persistence.");
        ExpectEqual(persisted.back().discovered.size(), size_t(1), "The new app is in the reported preferences.");

        lrp::media::MediaSessionUpdate stale;
        stale.sequence = 1;
        stale.sessions = { MakeSession(L"Old", L"", L"Spotify.exe") };
        lane.UpdateSessions(stale);
        ExpectEqual(decisions.size(), size_t(1), "Out-of-order updates are dropped.");

        auto preferences = lane.Preferences();
        lrp::media::SetDiscoveredSourceEnabled(preferences, L"app:fooplayer", true);
        lane.SetPreferences(preferences);
        lane.Reevaluate();
        Expect(decisions.back().media.has_value(), "Enabling the app shows it on the next evaluation.");

        lrp::media::MediaSessionUpdate messenger;
        messenger.sequence = 3;
        messenger.sessions = { MakeSession(L"Call", L"", L"TelegramDesktop.exe") };
        lane.UpdateSessions(messenger);
        ExpectEqual(persisted.size(), size_t(1), "Messaging apps are not offered as discovered apps.");

        lane.Reset();
        lrp::media::MediaSessionUpdate afterReset;
        afterReset.sequence = 3;
        lane.UpdateSessions(afterReset);
        ExpectEqual(decisions.size(), size_t(3), "Reset keeps the sequence so queued stale updates stay dropped.");
    }

    // --- Settings codec ---------------------------------------------------------------

    void TestSettingsJsonRoundTrip()
    {
        lrp::settings::PersistedSettings settings;
        settings.media.showTimestamps = false;
        settings.media.blockedAppSiteTermsRaw = L"podcast; \"quoted\"";
        settings.behavior.themeMode = AppThemeMode::Light;
        settings.creative.priority = CreativePriorityMode::PreferMedia;
        lrp::media::SetCatalogSourceEnabled(settings.media.sources, L"twitch", false);
        settings.media.sources.discovered.push_back({ L"app:fooplayer", L"Foo Player", L"FooPlayer.exe", true, 1234 });

        const auto json = lrp::settings::SerializeSettingsJson(settings, L"2026-10-25T00:00:00Z");
        Expect(json.find(L"\"schemaVersion\":3") != std::wstring::npos, "Documents are written as schema 3.");
        Expect(json.find(L"StrictBrowserPrivacy") == std::wstring::npos, "Removed settings are not written.");

        auto parsed = lrp::settings::ParseSettingsJson(json, lrp::settings::PersistedSettings{});
        Expect(parsed.parsed && parsed.issues.empty(), "A written document parses cleanly.");
        ExpectEqual(parsed.schemaVersion, 3, "The schema version is read back.");
        Expect(!parsed.settings.media.showTimestamps, "Flat settings round-trip.");
        ExpectEqual(parsed.settings.media.blockedAppSiteTermsRaw, settings.media.blockedAppSiteTermsRaw, "Strings round-trip.");
        Expect(parsed.settings.behavior.themeMode == AppThemeMode::Light, "Enums round-trip.");
        Expect(parsed.settings.media.sources == settings.media.sources, "The source allowlist round-trips.");
    }

    void TestSettingsJsonLegacyAndInvalid()
    {
        lrp::settings::PersistedSettings base;
        base.media.showPaused = false;
        lrp::media::SetCatalogSourceEnabled(base.media.sources, L"vlc", false);

        auto legacy = lrp::settings::ParseSettingsJson(
            L"{\"schemaVersion\":2,\"StrictBrowserPrivacy\":true,\"ShowAlbumArt\":false}", base);
        Expect(legacy.parsed, "Version 2 exports still import.");
        Expect(!legacy.settings.media.showAlbumArt, "Known version 2 keys are applied.");
        Expect(!legacy.settings.media.showPaused, "Missing keys keep the base value.");
        Expect(!lrp::media::IsCatalogSourceEnabled(legacy.settings.media.sources, L"vlc"),
            "A document without MediaSources keeps the base allowlist.");
        Expect(legacy.issues.empty(), "Removed keys are ignored silently.");

        auto broken = lrp::settings::ParseSettingsJson(L"{not json", base);
        Expect(!broken.parsed && !broken.issues.empty(), "Invalid JSON is reported.");
        Expect(!broken.settings.media.showPaused, "Invalid JSON leaves the base untouched.");

        auto future = lrp::settings::ParseSettingsJson(L"{\"schemaVersion\":9,\"ShowPaused\":true}", base);
        Expect(future.parsed && future.settings.media.showPaused, "Newer documents still apply known keys.");
        Expect(!future.issues.empty(), "Newer documents are flagged.");

        auto hostile = lrp::settings::ParseSettingsJson(
            L"{\"MediaSources\":{\"catalog\":{\"spotify\":\"no\",\"bogus\":false},"
            L"\"discovered\":[{\"appUserModelId\":\"Chrome\",\"enabled\":true},{\"appUserModelId\":\"Real.exe\",\"enabled\":true},42]}}",
            base);
        Expect(hostile.parsed, "Malformed source entries do not fail the document.");
        Expect(lrp::media::IsCatalogSourceEnabled(hostile.settings.media.sources, L"spotify"), "Non-boolean toggles are ignored.");
        ExpectEqual(hostile.settings.media.sources.discovered.size(), size_t(1), "Only valid discovered apps survive.");
        ExpectEqual(hostile.settings.media.sources.discovered.front().key, std::wstring(L"app:real"), "Keys are derived, not trusted.");
    }

    void TestLiveHintTimeline()
    {
        const auto clock = ClockAt(0s);
        auto session = MakeSession(L"Song", L"Band", L"Chrome");
        int position = 0;
        int duration = 0;

        Expect(lrp::media::TryGetLiveHintTimeline(session.info, SnapshotWithHint(MakeHint(L"Song", L"Band", L"youtube", L"YouTube"), clock, 2s), clock, position, duration),
            "Fresh matching hint should drive the live timeline.");
        ExpectEqual(position, 32, "Live position extrapolates by hint age while playing.");
        ExpectEqual(duration, 200, "Live duration comes from the hint.");

        Expect(!lrp::media::TryGetLiveHintTimeline(session.info, SnapshotWithHint(MakeHint(L"Song", L"Band", L"youtube", L"YouTube"), clock, 6s), clock, position, duration),
            "Hints older than 5 s should not drive the live timeline.");

        auto desktop = MakeSession(L"Song", L"Band", L"Spotify.exe");
        Expect(!lrp::media::TryGetLiveHintTimeline(desktop.info, SnapshotWithHint(MakeHint(L"Song", L"Band", L"youtube", L"YouTube"), clock), clock, position, duration),
            "Desktop sessions never take a browser timeline.");

        auto ytm = MakeHint(L"Song", L"Band", L"youtube_music", L"YouTube Music");
        Expect(!lrp::media::TryGetLiveHintTimeline(session.info, SnapshotWithHint(ytm, clock), clock, position, duration),
            "YouTube Music hints need the player-bar clock rule.");
    }

    void TestTimelineDriftFallback()
    {
        const auto clock = ClockAt(0s);
        auto detector = MakeSession(L"Song", L"Band", L"Chrome").info;
        detector.position = 10s;
        detector.duration = 200s;

        auto hint = MakeHint(L"Song", L"Band", L"youtube", L"YouTube");
        hint.positionSeconds = 400;
        hint.durationSeconds = 600;
        hint.confidence = 90;
        hint.updatedAt = clock.steadyNow - 10s;

        auto merged = detector;
        merged.position = 400s;
        merged.duration = 600s;
        lrp::media::ApplyTimelineDriftFallback(merged, detector, hint, clock);
        ExpectEqual(merged.duration, std::chrono::seconds(200), "Huge drift falls back to the detector timeline.");
        Expect(merged.detectionReason.find(L"timeline-fallback:detector") != std::wstring::npos, "The fallback is recorded.");
    }
}

namespace lrp::tests
{
    void RunMediaTests()
    {
        TestBrowserHintParserAcceptsValidHint();
        TestBrowserHintParserRejectsBadPayloads();
        TestBrowserHintParserClearAndCaps();
        TestBrowserHintStoreFreshnessAndSequence();
        TestMediaSourceIdentity();
        TestMediaCatalogCoverage();
        TestMediaSourcePolicy();
        TestMediaSourcePolicyCapAndSanitize();
        TestArbiterShowsAllowedDesktopSource();
        TestArbiterBrowserNeedsMatchingHint();
        TestArbiterBindsHintToOneBrowserSession();
        TestArbiterSynthesizesFromHintWithoutBrowserSession();
        TestArbiterPrefersPlayingThenCurrentThenRecent();
        TestArbiterPrivacyLayer();
        TestMediaLaneController();
        TestSettingsJsonRoundTrip();
        TestSettingsJsonLegacyAndInvalid();
        TestLiveHintTimeline();
        TestTimelineDriftFallback();
    }
}
