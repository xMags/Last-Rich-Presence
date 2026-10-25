#include "MediaTests.h"

#include "TestHarness.h"

#include "media/BrowserHintMerger.h"
#include "media/BrowserHintParser.h"
#include "media/BrowserHintStore.h"
#include "media/MediaPrivacyFilter.h"

#include <chrono>
#include <string>

namespace
{
    using namespace std::chrono_literals;
    using lrp::media::BrowserHint;
    using lrp::media::BrowserHintMessage;
    using lrp::media::BrowserHintSnapshot;
    using lrp::media::BrowserHintStore;
    using lrp::media::MergeClock;
    using lrp::media::MergeMode;
    using lrp::tests::Expect;
    using lrp::tests::ExpectEqual;

    // Fixed reference instants keep merge-rule tests deterministic.
    const auto kSteadyBase = std::chrono::steady_clock::time_point{} + 10'000s;
    const auto kSystemBase = std::chrono::system_clock::time_point{} + 1'700'000'000s;

    MergeClock ClockAt(std::chrono::seconds offset)
    {
        return { kSteadyBase + offset, kSystemBase + offset };
    }

    std::string HintJson(const std::string& dataFields, const std::string& envelope = "")
    {
        return "{\"schemaVersion\":1,\"kind\":\"hint\",\"source\":\"lrp-browser-extension\"" + envelope +
            ",\"data\":{" + dataFields + "}}";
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

    BrowserHintSnapshot ConnectedWithoutHint(const MergeClock& clock)
    {
        BrowserHintStore store;
        BrowserHintMessage clear;
        clear.isClear = true;
        store.Accept(clear, clock.steadyNow - 1s);
        return store.Snapshot(clock.steadyNow);
    }

    MediaInfo MakeSession(std::wstring title, std::wstring artist, std::wstring sourceName, std::wstring displayName)
    {
        MediaInfo info;
        info.title = std::move(title);
        info.artist = std::move(artist);
        info.sourceName = std::move(sourceName);
        info.sourceDisplayName = std::move(displayName);
        info.isPlaying = true;
        info.position = 30s;
        info.duration = 200s;
        info.startTime = kSystemBase - 30s;
        return info;
    }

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

    void TestMergeDetectorOnlyForDesktopApps()
    {
        const auto clock = ClockAt(0s);
        auto spotify = MakeSession(L"Track", L"Artist", L"Spotify.exe", L"Spotify");
        auto hints = SnapshotWithHint(MakeHint(L"Video", L"Channel", L"youtube", L"YouTube"), clock);

        auto merge = lrp::media::ResolveMergePolicy(spotify, hints, clock);
        ExpectEqual(merge.mode, MergeMode::DetectorOnly, "Desktop apps should not take browser hints.");
        ExpectEqual(merge.media.title, std::wstring(L"Track"), "Desktop title should be kept.");
    }

    void TestMergeAppliesStrictBrowserHint()
    {
        const auto clock = ClockAt(0s);
        auto chrome = MakeSession(L"Song (Official Video)", L"", L"Chrome", L"Web Player");
        auto hint = MakeHint(L"Song", L"Band", L"youtube", L"YouTube");
        auto merge = lrp::media::ResolveMergePolicy(chrome, SnapshotWithHint(hint, clock), clock);

        ExpectEqual(merge.mode, MergeMode::ExtensionApplied, "Matching browser hint should apply.");
        ExpectEqual(merge.media.title, std::wstring(L"Song"), "Hint title should win.");
        ExpectEqual(merge.media.artist, std::wstring(L"Band"), "Hint artist should fill in.");
        ExpectEqual(merge.media.sourceDisplayName, std::wstring(L"YouTube"), "Hint service becomes the source.");
        ExpectEqual(merge.media.detectionReason, std::wstring(L"extension:test-rule@youtube"), "Reason records rule and site.");
    }

    void TestMergeSynthesizesFromHintAlone()
    {
        const auto clock = ClockAt(0s);
        auto merge = lrp::media::ResolveMergePolicy(MediaInfo{}, SnapshotWithHint(MakeHint(L"Song", L"Band", L"spotify", L"Spotify"), clock), clock);
        ExpectEqual(merge.mode, MergeMode::ExtensionSynthesized, "Hint should synthesize media without a session.");
        ExpectEqual(merge.media.title, std::wstring(L"Song"), "Synthesized title comes from the hint.");
        Expect(merge.media.startTime == clock.systemNow - 30s, "Synthesized start time derives from hint position.");
    }

    void TestMergePendingAndPausedBrowser()
    {
        const auto clock = ClockAt(0s);
        auto chrome = MakeSession(L"Random Tab", L"", L"Chrome", L"Web Player");

        auto pending = lrp::media::ResolveMergePolicy(chrome, ConnectedWithoutHint(clock), clock);
        ExpectEqual(pending.mode, MergeMode::ExtensionPending, "Playing browser media waits for a hint.");
        ExpectEqual(pending.media.detectionReason, std::wstring(L"extension:pending"), "Pending reason is recorded.");

        chrome.isPlaying = false;
        auto paused = lrp::media::ResolveMergePolicy(chrome, ConnectedWithoutHint(clock), clock);
        ExpectEqual(paused.mode, MergeMode::NoMedia, "Paused browser media without a hint is dropped.");
        Expect(paused.media.title.empty(), "Dropped media should be empty.");

        auto disconnected = lrp::media::ResolveMergePolicy(chrome, BrowserHintSnapshot{}, clock);
        ExpectEqual(disconnected.mode, MergeMode::DetectorOnly, "Without the extension the detector stands alone.");
    }

    void TestMergeTimelineDriftFallback()
    {
        const auto clock = ClockAt(0s);
        auto chrome = MakeSession(L"Song", L"Band", L"Chrome", L"Web Player");
        chrome.position = 10s;
        chrome.duration = 200s;

        auto hint = MakeHint(L"Song", L"Band", L"youtube", L"YouTube");
        hint.positionSeconds = 400;
        hint.durationSeconds = 600;
        hint.confidence = 90;
        // Old enough that the drift guard does not treat the hint timeline as authoritative.
        auto hints = SnapshotWithHint(hint, clock, 10s);

        auto merge = lrp::media::ResolveMergePolicy(chrome, hints, clock);
        ExpectEqual(merge.mode, MergeMode::ExtensionApplied, "Strict match should apply.");
        merge.media.position = std::chrono::seconds(hint.positionSeconds);
        merge.media.duration = std::chrono::seconds(hint.durationSeconds);

        lrp::media::ApplyTimelineDriftFallback(merge, chrome, hints, clock);
        ExpectEqual(merge.media.duration, std::chrono::seconds(200), "Huge drift should fall back to the detector timeline.");
        Expect(merge.media.detectionReason.find(L"timeline-fallback:detector") != std::wstring::npos,
            "Fallback should be recorded in the reason.");
    }

    void TestLiveHintTimeline()
    {
        const auto clock = ClockAt(0s);
        auto chrome = MakeSession(L"Song", L"Band", L"Chrome", L"YouTube");
        int position = 0;
        int duration = 0;

        Expect(lrp::media::TryGetLiveHintTimeline(chrome, SnapshotWithHint(MakeHint(L"Song", L"Band", L"youtube", L"YouTube"), clock, 2s), clock, position, duration),
            "Fresh matching hint should drive the live timeline.");
        ExpectEqual(position, 32, "Live position extrapolates by hint age while playing.");
        ExpectEqual(duration, 200, "Live duration comes from the hint.");

        Expect(!lrp::media::TryGetLiveHintTimeline(chrome, SnapshotWithHint(MakeHint(L"Song", L"Band", L"youtube", L"YouTube"), clock, 6s), clock, position, duration),
            "Hints older than 5 s should not drive the live timeline.");

        auto ytm = MakeHint(L"Song", L"Band", L"youtube_music", L"YouTube Music");
        Expect(!lrp::media::TryGetLiveHintTimeline(chrome, SnapshotWithHint(ytm, clock), clock, position, duration),
            "YouTube Music hints need the player-bar clock rule.");
    }

    void TestPrivacyFilters()
    {
        auto whatsapp = MakeSession(L"Voice note", L"", L"5319275A.WhatsAppDesktop_cv1g1gvanyjgm!App", L"WhatsApp");
        Expect(lrp::media::IsBlockedMessengerMedia(whatsapp), "WhatsApp sessions are blocked.");

        auto browserTelegram = MakeSession(L"Telegram Web", L"", L"Chrome", L"Web Player");
        Expect(lrp::media::IsBlockedMessengerMedia(browserTelegram), "Messenger titles in browsers are blocked.");

        auto desktopTelegramTitle = MakeSession(L"telegram", L"", L"Spotify.exe", L"Spotify");
        Expect(!lrp::media::IsBlockedMessengerMedia(desktopTelegramTitle), "Desktop apps are only checked by source.");

        auto hint = MakeHint(L"x", L"", L"", L"Web");
        hint.pageHost = L"web.whatsapp.com";
        Expect(lrp::media::IsBlockedMessengerHint(hint), "Messenger hosts in hints are blocked.");

        auto spotify = MakeSession(L"Track", L"Artist", L"Spotify.exe", L"Spotify");
        auto blob = lrp::media::BuildMediaSearchBlob(spotify);
        Expect(lrp::media::MatchesAnyBlockedTerm(blob, { L"  ", L"SPOTIFY" }), "Blocked terms match case-insensitively.");
        Expect(!lrp::media::MatchesAnyBlockedTerm(blob, { L"vlc" }), "Unrelated terms do not match.");

        auto adult = MakeSession(L"Some NSFW clip", L"", L"VLC", L"VLC");
        Expect(lrp::media::IsSensitiveMedia(adult, true, false), "Sensitive keywords are caught when enabled.");
        Expect(!lrp::media::IsSensitiveMedia(adult, false, false), "Sensitive keywords are ignored when disabled.");

        auto unknownBrowser = MakeSession(L"Some page", L"", L"Chrome", L"Web Player");
        Expect(lrp::media::IsSensitiveMedia(unknownBrowser, true, false), "Unknown browser media without artist is private.");
        unknownBrowser.artist = L"Someone";
        Expect(!lrp::media::IsSensitiveMedia(unknownBrowser, true, false), "Unknown browser media with artist passes non-strict.");
        Expect(lrp::media::IsSensitiveMedia(unknownBrowser, true, true), "Strict mode hides unknown browser media.");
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
        TestMergeDetectorOnlyForDesktopApps();
        TestMergeAppliesStrictBrowserHint();
        TestMergeSynthesizesFromHintAlone();
        TestMergePendingAndPausedBrowser();
        TestMergeTimelineDriftFallback();
        TestLiveHintTimeline();
        TestPrivacyFilters();
    }
}
