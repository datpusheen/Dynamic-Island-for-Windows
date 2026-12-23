#include ".build/lyrics_timeline_core.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

#define CHECK(expr)                                                                     \
    do {                                                                                \
        if (!(expr)) {                                                                  \
            std::printf("  FAIL: %s (line %d)\n", #expr, __LINE__);                     \
            return false;                                                               \
        }                                                                               \
    } while (0)

constexpr int64_t MsToTicks(int64_t ms) {
    return ms * MediaTimelineCore::kTicksPerMs;
}

MediaTimelineCore::SmtcSample MakeSample(bool sameTrack, bool playing, int64_t rawPosMs,
                                         int64_t endMs, int64_t stampWinRtMs, int64_t nowWinRtMs,
                                         int64_t nowMonoMs, double rate = 1.0) {
    MediaTimelineCore::SmtcSample s;
    s.sameTrack = sameTrack;
    s.playing = playing;
    s.rawPos = MsToTicks(rawPosMs);
    s.endTicks = MsToTicks(endMs);
    s.timelineStamp = MsToTicks(stampWinRtMs);
    s.nowWinRtTicks = MsToTicks(nowWinRtMs);
    s.nowMonotonicMs = nowMonoMs;
    s.playbackRate = rate;
    return s;
}

bool TestSubDeadbandJitterIgnored() {
    using namespace MediaTimelineCore;
    ReconcilerState st;
    ClockAnchor a = Reconcile(ClockAnchor{}, MakeSample(false, true, 10000, 180000, 1000, 1000, 1000), st);
    CHECK(a.positionTicks == MsToTicks(10000));
    CHECK(a.lastUpdatedTicks == 1000);

    // +100ms forward jitter within deadband (<= 120ms)
    ClockAnchor b = Reconcile(a, MakeSample(true, true, 11600, 180000, 2500, 2500, 2500), st);
    CHECK(b.positionTicks == a.positionTicks);
    CHECK(b.lastUpdatedTicks == a.lastUpdatedTicks);
    CHECK(b.slewTargetTicks == 0);

    // -115ms backward jitter within deadband
    ClockAnchor c = Reconcile(b, MakeSample(true, true, 12885, 180000, 4000, 4000, 4000), st);
    CHECK(c.positionTicks == a.positionTicks);
    CHECK(c.lastUpdatedTicks == a.lastUpdatedTicks);
    CHECK(c.slewTargetTicks == 0);

    // Exact 120ms boundary still ignored
    ClockAnchor d = Reconcile(c, MakeSample(true, true, 14380, 180000, 5500, 5500, 5500), st);
    CHECK(d.positionTicks == a.positionTicks);
    CHECK(d.lastUpdatedTicks == a.lastUpdatedTicks);
    return true;
}

bool TestAppleMusicJitterSlewStrictlyMonotonic() {
    using namespace MediaTimelineCore;
    ReconcilerState st;
    int64_t nowMs = 10000;
    ClockAnchor anchor = Reconcile(ClockAnchor{}, MakeSample(false, true, 30000, 210000, nowMs, nowMs, nowMs), st);
    int64_t lastRendered = EvaluatePositionTicks(anchor, nowMs);

    const int64_t offsets[] = {+450, -480, +300};
    for (int64_t off : offsets) {
        nowMs += 1500;
        const int64_t nominalTarget = EvaluateCommittedTargetTicks(anchor, nowMs);
        const int64_t samplePosMs = nominalTarget / kTicksPerMs + off;
        anchor = Reconcile(anchor, MakeSample(true, true, samplePosMs, 210000, nowMs, nowMs, nowMs), st);

        CHECK(anchor.slewDurationMs >= kMinSlewDurationMs);
        const int64_t slewEnd = nowMs + anchor.slewDurationMs;
        int64_t lastT = nowMs;
        for (int64_t t = nowMs; t <= slewEnd + 50; t += 10) {
            const int64_t cur = EvaluatePositionTicks(anchor, t);
            CHECK(cur >= lastRendered);  // strictly non-decreasing: zero backward snap
            lastRendered = cur;
            lastT = t;
        }
        const int64_t expectedAtEnd = MsToTicks(samplePosMs + (lastT - nowMs));
        CHECK(std::llabs(lastRendered - expectedAtEnd) <= MsToTicks(1));
        nowMs = slewEnd + 50;
    }
    return true;
}

bool TestSpotifyStaleLastUpdatedTimeNeverSelfConfirms() {
    using namespace MediaTimelineCore;
    ReconcilerState st;
    ClockAnchor a = Reconcile(ClockAnchor{}, MakeSample(false, true, 50000, 240000, 10000, 10000, 10000), st);

    // Poll 1: stale LastUpdatedTime refreshed (+5000ms) while rawPos is stuck at 50000ms.
    // Extrapolated position is still 50000ms while predictedNow is 55000ms (-5s behind).
    ClockAnchor p1 = Reconcile(a, MakeSample(true, true, 50000, 240000, 15000, 15000, 15000), st);
    CHECK(p1.positionTicks == a.positionTicks);
    CHECK(EvaluatePositionTicks(p1, 15000) == MsToTicks(55000));
    CHECK(st.hasPendingBackwardSeek);

    // Poll 2: identical unchanged snapshot 1.5s later — must NOT self-confirm.
    ClockAnchor p2 = Reconcile(p1, MakeSample(true, true, 50000, 240000, 15000, 16500, 16500), st);
    CHECK(p2.positionTicks == a.positionTicks);
    CHECK(EvaluatePositionTicks(p2, 16500) == MsToTicks(56500));

    // Poll 3: player bumps LastUpdatedTime AGAIN without advancing rawPos — still must NOT confirm.
    ClockAnchor p3 = Reconcile(p2, MakeSample(true, true, 50000, 240000, 18000, 18000, 18000), st);
    CHECK(p3.positionTicks == a.positionTicks);
    CHECK(EvaluatePositionTicks(p3, 18000) == MsToTicks(58000));

    // Real update arrives matching current position -> clears pending and stays aligned.
    ClockAnchor p4 = Reconcile(p3, MakeSample(true, true, 59500, 240000, 19500, 19500, 19500), st);
    CHECK(!st.hasPendingBackwardSeek);
    CHECK(EvaluatePositionTicks(p4, 19500) == MsToTicks(59500));
    return true;
}

bool TestGenuineBackwardSeekConfirms() {
    using namespace MediaTimelineCore;
    // Case 1: Active-ticking player publishes two distinct advancing updates from 20000ms.
    {
        ReconcilerState st;
        ClockAnchor a = Reconcile(ClockAnchor{}, MakeSample(false, true, 60000, 240000, 1000, 1000, 1000), st);
        ClockAnchor p1 = Reconcile(a, MakeSample(true, true, 20000, 240000, 2500, 2500, 2500), st);
        CHECK(EvaluatePositionTicks(p1, 2500) == MsToTicks(61500));  // held pending first poll
        CHECK(st.hasPendingBackwardSeek);

        ClockAnchor p2 = Reconcile(p1, MakeSample(true, true, 21500, 240000, 4000, 4000, 4000), st);
        CHECK(!st.hasPendingBackwardSeek);
        CHECK(EvaluatePositionTicks(p2, 4000) == MsToTicks(21500));
    }
    // Case 2: Static-anchor player publishes a new rawPos != lastAcceptedRawPos and holds >= 400ms.
    {
        ReconcilerState st;
        ClockAnchor a = Reconcile(ClockAnchor{}, MakeSample(false, true, 60000, 240000, 1000, 1000, 1000), st);
        ClockAnchor p1 = Reconcile(a, MakeSample(true, true, 25000, 240000, 2500, 2500, 2500), st);
        CHECK(EvaluatePositionTicks(p1, 2500) == MsToTicks(61500));
        ClockAnchor p2 = Reconcile(p1, MakeSample(true, true, 25000, 240000, 2500, 3000, 3000), st);
        CHECK(!st.hasPendingBackwardSeek);
        CHECK(EvaluatePositionTicks(p2, 3000) == MsToTicks(25500));
    }
    return true;
}

bool TestForwardSeekAndEndOfTrackClamp() {
    using namespace MediaTimelineCore;
    ReconcilerState st;
    ClockAnchor a = Reconcile(ClockAnchor{}, MakeSample(false, true, 10000, 120000, 1000, 1000, 1000), st);
    // Forward jump > 2s snaps immediately.
    ClockAnchor jumped = Reconcile(a, MakeSample(true, true, 45000, 120000, 2500, 2500, 2500), st);
    CHECK(EvaluatePositionTicks(jumped, 2500) == MsToTicks(45000));
    CHECK(jumped.slewTargetTicks == 0);

    // Near end of track: age exceeds endTicks - rawPos -> clamps to endTicks, never reverts to rawPos.
    ClockAnchor nearEnd = Reconcile(jumped, MakeSample(true, true, 118000, 120000, 3000, 8000, 8000), st);
    CHECK(EvaluatePositionTicks(nearEnd, 8000) == MsToTicks(120000));
    return true;
}

bool TestPlaybackRateAndRateChange() {
    using namespace MediaTimelineCore;
    ReconcilerState st;
    // 1.25x playback rate
    ClockAnchor a = Reconcile(ClockAnchor{}, MakeSample(false, true, 10000, 300000, 1000, 1000, 1000, 1.25), st);
    CHECK(EvaluatePositionTicks(a, 5000) == MsToTicks(15000));  // +4000ms * 1.25 = +5000ms

    // 0.75x mid-track transition preserves exact renderedNow without discontinuity.
    const int64_t beforeSwitch = EvaluatePositionTicks(a, 5000);
    ClockAnchor b = Reconcile(a, MakeSample(true, true, 15000, 300000, 5000, 5000, 5000, 0.75), st);
    CHECK(EvaluatePositionTicks(b, 5000) == beforeSwitch);
    CHECK(EvaluatePositionTicks(b, 9000) == MsToTicks(18000));  // +4000ms * 0.75 = +3000ms
    return true;
}

bool TestLocalUiScrubNotRevertedByStalePoll() {
    using namespace MediaTimelineCore;
    ReconcilerState st;
    ClockAnchor a = Reconcile(ClockAnchor{}, MakeSample(false, true, 10000, 180000, 1000, 1000, 1000), st);
    CHECK(st.lastAcceptedRawPos == MsToTicks(10000));

    // User scrubs to 90000ms locally.
    ClockAnchor scrubbed = a;
    scrubbed.positionTicks = MsToTicks(90000);
    scrubbed.lastUpdatedTicks = 2000;
    scrubbed.slewTargetTicks = 0;
    scrubbed.slewDurationMs = 0;
    scrubbed.scrubSeq++;

    // Unchanged pre-scrub SMTC reading arrives at t=2500ms -> must NOT revert scrub.
    ClockAnchor kept = Reconcile(scrubbed, MakeSample(true, true, 10000, 180000, 1000, 2500, 2500), st);
    CHECK(EvaluatePositionTicks(kept, 2500) == MsToTicks(90500));

    // Fresh SMTC reading confirming the scrubbed position clears pending state cleanly.
    ClockAnchor confirmed = Reconcile(kept, MakeSample(true, true, 91000, 180000, 3000, 3000, 3000), st);
    CHECK(!st.hasPendingBackwardSeek);
    CHECK(EvaluatePositionTicks(confirmed, 3000) == MsToTicks(91000));
    return true;
}

bool TestParseLyricsFileWordEndMsAndLitChars() {
    const std::wstring yaml =
        L"lines:\n"
        L"- text: đến, thế giới sẽ dịu dàng với em hơn\n"
        L"  start_ms: 1000\n"
        L"  end_ms: 5200\n"
        L"  words:\n"
        L"  - text: đến,\n"
        L"    start_ms: 1000\n"
        L"    end_ms: 2500\n"  // 1500ms held word (would have stalled at 850ms under heuristic!)
        L"  - text: thế\n"
        L"    start_ms: 2500\n"
        L"    end_ms: 2700\n"  // 200ms crisp word followed by a 700ms pause before "giới"
        L"  - text: giới\n"
        L"    start_ms: 3400\n"
        L"  - text: sẽ\n"
        L"    start_ms: 3800\n"
        L"    end_ms: 4100\n"
        L"  - text: dịu\n"
        L"    start_ms: 4100\n"
        L"    end_ms: 4400\n"
        L"  - text: dàng\n"
        L"    start_ms: 4400\n"
        L"    end_ms: 4650\n"
        L"  - text: với\n"
        L"    start_ms: 4650\n"
        L"    end_ms: 4850\n"
        L"  - text: em\n"
        L"    start_ms: 4850\n"
        L"    end_ms: 5000\n"
        L"  - text: hơn\n"
        L"    start_ms: 5000\n"
        L"    end_ms: 5200\n";

    std::vector<LyricsLine> lines = ParseLyricsFile(yaml);
    CHECK(lines.size() == 1);
    const LyricsLine& line = lines[0];
    CHECK(line.words.size() == 9);
    CHECK(line.words[0].endMs == 2500);
    CHECK(line.words[1].endMs == 2700);
    CHECK(line.words[2].endMs == -1);  // absent end_ms preserved as unknown

    // Held word "đến," (1000..2500ms, letters [0..3)): at 2100ms (past heuristic 1850ms),
    // must still be progressing smoothly (NOT yet fully lit at letterEnd=3).
    const double heldAt2100 = KaraokeTiming::LitChars(line, 6000, 0.30, 2100);
    CHECK(heldAt2100 > 2.0 && heldAt2100 < 2.9);
    const double heldAt2450 = KaraokeTiming::LitChars(line, 6000, 0.30, 2450);
    CHECK(heldAt2450 > heldAt2100 && heldAt2450 < 3.0);

    // Crisp word "thế" (2500..2700ms) followed by 700ms pause until 3400ms:
    // must finish right at 2700ms and stay at wordEnd of "thế" (start of "giới").
    const double crispAt2700 = KaraokeTiming::LitChars(line, 6000, 0.30, 2700);
    CHECK(std::fabs(crispAt2700 - static_cast<double>(line.words[2].charStart)) < 0.001);

    // Word without end_ms ("giới", 3400..3800ms) falls back cleanly to heuristic / next start.
    const double fallbackMid = KaraokeTiming::LitChars(line, 6000, 0.30, 3600);
    CHECK(fallbackMid > static_cast<double>(line.words[2].charStart));
    CHECK(fallbackMid < static_cast<double>(line.words[3].charStart));
    return true;
}

bool TestNormalizeLyricsLabels() {
    CHECK(NormalizeLyricsProviderLabel(L"lrc.red / BiniLyrics") == L"lrc.red");
    CHECK(NormalizeLyricsProviderLabel(L"lrc.red") == L"lrc.red");
    CHECK(NormalizeLyricsProviderLabel(L"LRCLIB") == L"LRCLIB");
    CHECK(NormalizeLyricsProviderLabel(L"Spicy Lyrics") == L"Spicy Lyrics");
    CHECK(NormalizeLyricsProviderLabel(L"") == L"");

    CHECK(NormalizeLyricsAttributionText(L"Lyrics: lrc.red / BiniLyrics") == L"Lyrics: lrc.red");
    CHECK(NormalizeLyricsAttributionText(L"Lyrics: lrc.red") == L"Lyrics: lrc.red");
    CHECK(NormalizeLyricsAttributionText(L"Lyrics: LRCLIB") == L"Lyrics: LRCLIB");
    CHECK(NormalizeLyricsAttributionText(L"Lyrics: Spicy Lyrics (maker)") == L"Lyrics: Spicy Lyrics (maker)");
    CHECK(NormalizeLyricsAttributionText(L"") == L"");
    return true;
}

void RunTest(const char* name, bool (*fn)()) {
    std::printf("RUN  %s\n", name);
    if (fn()) {
        ++g_passed;
        std::printf("PASS %s\n", name);
    } else {
        ++g_failed;
    }
}

}  // namespace

int main() {
    RunTest("TestSubDeadbandJitterIgnored", TestSubDeadbandJitterIgnored);
    RunTest("TestAppleMusicJitterSlewStrictlyMonotonic", TestAppleMusicJitterSlewStrictlyMonotonic);
    RunTest("TestSpotifyStaleLastUpdatedTimeNeverSelfConfirms", TestSpotifyStaleLastUpdatedTimeNeverSelfConfirms);
    RunTest("TestGenuineBackwardSeekConfirms", TestGenuineBackwardSeekConfirms);
    RunTest("TestForwardSeekAndEndOfTrackClamp", TestForwardSeekAndEndOfTrackClamp);
    RunTest("TestPlaybackRateAndRateChange", TestPlaybackRateAndRateChange);
    RunTest("TestLocalUiScrubNotRevertedByStalePoll", TestLocalUiScrubNotRevertedByStalePoll);
    RunTest("TestParseLyricsFileWordEndMsAndLitChars", TestParseLyricsFileWordEndMsAndLitChars);
    RunTest("TestNormalizeLyricsLabels", TestNormalizeLyricsLabels);

    std::printf("\nSummary: %d/%d passed\n", g_passed, g_passed + g_failed);
    return g_failed == 0 ? 0 : 1;
}
