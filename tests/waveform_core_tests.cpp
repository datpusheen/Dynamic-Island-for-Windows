#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>

#include ".build/waveform_core.hpp"

namespace {

int g_passed = 0;
int g_failed = 0;
int g_testsTotal = 0;

void Check(bool cond, const char* expr, int line) {
    if (!cond) {
        std::printf("  FAIL line %d: %s\n", line, expr);
        ++g_failed;
    }
}

#define EXPECT(expr) Check((expr), #expr, __LINE__)

bool Near(float a, float b, float eps = 1e-4f) {
    return std::fabs(a - b) <= eps;
}

void RunTest(const char* name, const std::function<void()>& fn) {
    ++g_testsTotal;
    const int before = g_failed;
    std::printf("RUN  %s\n", name);
    fn();
    if (g_failed == before) {
        std::printf("PASS %s\n", name);
        ++g_passed;
    } else {
        std::printf("FAIL %s\n", name);
    }
}

void FeedSine(WaveformCore::SpectrumEngine& engine, float freqHz, float amp,
              int totalSamples, float sampleRate = 48000.0f) {
    constexpr float kTwoPi = 6.283185307179586f;
    for (int n = 0; n < totalSamples; ++n) {
        const float s = amp * std::sin(kTwoPi * freqHz * static_cast<float>(n) / sampleRate);
        engine.PushMono(s, sampleRate);
    }
}

void TestFftBandIsolationAndKickExpansiveness() {
    const float testFreqs[6] = {60.0f, 120.0f, 320.0f, 1000.0f, 3000.0f, 7000.0f};
    for (int expected = 0; expected < 6; ++expected) {
        WaveformCore::SpectrumEngine eng;
        FeedSine(eng, testFreqs[expected], 0.45f, 8192);
        const float peak = eng.output[static_cast<size_t>(expected)];
        EXPECT(peak > 0.25f && peak <= 1.0f);
        for (int b = 0; b < 6; ++b) {
            if (b == expected) continue;
            EXPECT(eng.output[static_cast<size_t>(b)] < peak * 0.25f);
        }
    }

    // Bar 0's expansive exponent (1.15) keeps low kick energy clearly below full kick peaks
    // (avoiding flat compressed bars).
    WaveformCore::SpectrumEngine quietKick;
    WaveformCore::SpectrumEngine loudKick;
    quietKick.globalPeak = 0.45f;  // preGain = 1.0 (bit-exact Apple full scale)
    loudKick.globalPeak = 0.45f;
    FeedSine(quietKick, 60.0f, 0.10f, 12288);
    FeedSine(loudKick, 60.0f, 0.45f, 12288);
    EXPECT(loudKick.output[0] > quietKick.output[0] * 3.0f);
}

void TestTransientPunchAndLowVolumeConsistency() {
    // Sudden onset after silence should punch sharply higher than steady-state of the same sine.
    WaveformCore::SpectrumEngine eng;
    eng.globalPeak = 0.45f;
    // Prime silence.
    for (int i = 0; i < 4096; ++i) eng.PushMono(0.0f, 48000.0f);
    // First analysis window after sudden 1 kHz onset (punch[3] = 11.5).
    FeedSine(eng, 1000.0f, 0.18f, 2048);
    const float attackPeak = eng.output[3];
    // Hold steady-state so 3-tap reference catches up and punch fades.
    FeedSine(eng, 1000.0f, 0.18f, 16384);
    const float steadyVal = eng.output[3];
    EXPECT(attackPeak > steadyVal);

    // Lower Windows mixer volume (~0.20 peak) stays responsive via gentle global preGain.
    WaveformCore::SpectrumEngine lowVol;
    FeedSine(lowVol, 120.0f, 0.20f, 8192);
    EXPECT(lowVol.output[1] > 0.35f);

    // Silence decays cleanly to exact 0.0.
    for (int i = 0; i < 16384; ++i) lowVol.PushMono(0.0f, 48000.0f);
    for (int b = 0; b < 6; ++b) {
        EXPECT(lowVol.output[static_cast<size_t>(b)] == 0.0f);
    }
}

void TestAppleLayoutAndWidthExpansion() {
    // Collapsed pill rect (28x20).
    const WaveformCore::BarLayout pill = WaveformCore::ComputeBarLayout(100.0f, 10.0f, 128.0f, 30.0f);
    EXPECT(pill.count == 6);
    EXPECT(Near(pill.clusterRight, 128.0f));
    EXPECT(Near(pill.baseWidth, pill.slotWidth * 0.50f));
    EXPECT(Near(pill.minHeight, pill.baseWidth));
    EXPECT(Near(pill.centerY, 20.0f));
    EXPECT(pill.maxHeight >= pill.minHeight);

    // Dynamic width expansion matches Apple MRUWaveformView xScaleMultiplier (14.5% growth capped at 72% slot).
    const float wRest = pill.BarWidthForAmp(0.0f);
    const float wPeak = pill.BarWidthForAmp(1.0f);
    EXPECT(Near(wRest, pill.baseWidth));
    EXPECT(wPeak > wRest);
    EXPECT(wPeak <= pill.slotWidth * 0.72f + 1e-4f);
    EXPECT(Near(pill.BarHeightForAmp(0.0f), pill.minHeight));
    EXPECT(Near(pill.BarHeightForAmp(1.0f), pill.maxHeight));

    // Wide Lyrics tab rect (56x18): aspect cap keeps cluster sleek and right-aligned.
    const WaveformCore::BarLayout lyrics = WaveformCore::ComputeBarLayout(0.0f, 0.0f, 56.0f, 18.0f);
    EXPECT(lyrics.count == 6);
    EXPECT(Near(lyrics.clusterRight, 56.0f));
    EXPECT(Near(lyrics.clusterRight - lyrics.clusterLeft, 18.0f * WaveformCore::kMaxAspectRatio, 1e-3f));
    EXPECT(lyrics.clusterLeft > 0.0f);
}

void TestAppleSpringRefreshParityAndPauseSettle() {
    const WaveformCore::GradientStops stops =
        WaveformCore::SynthesizeAnalogousGradient({0.25f, 0.72f, 0.95f});
    const float zero[6] = {};
    const float pulse[6] = {0.9f, 0.7f, 0.5f, 0.8f, 0.4f, 0.6f};

    // Refresh-rate parity across 60 Hz, 120 Hz, and 240 Hz.
    auto simulate = [&](int hz) {
        WaveformCore::Animator anim;
        const float dt = 1.0f / static_cast<float>(hz);
        anim.Step(dt, true, zero, stops);
        const int steps = hz / 5;  // 200 ms into transient
        for (int i = 0; i < steps; ++i) {
            anim.Step(dt, true, pulse, stops);
        }
        return anim.bars[0].height;
    };

    const float h60 = simulate(60);
    const float h120 = simulate(120);
    const float h240 = simulate(240);
    EXPECT(std::fabs(h60 - h120) < 0.025f);
    EXPECT(std::fabs(h120 - h240) < 0.015f);

    // Pause collapse settles cleanly in < 0.50 s and sets IsTransitioning() == false.
    WaveformCore::Animator anim;
    anim.Step(0.016f, true, pulse, stops);
    for (int i = 0; i < 6; ++i) {
        anim.bars[static_cast<size_t>(i)].height = 1.0f;
        anim.bars[static_cast<size_t>(i)].velocity = 0.0f;
    }
    float elapsed = 0.0f;
    constexpr float dt = 1.0f / 60.0f;
    while (elapsed < 0.50f && anim.IsTransitioning()) {
        anim.Step(dt, false, zero, stops);
        elapsed += dt;
    }
    EXPECT(elapsed <= 0.50f);
    EXPECT(!anim.IsTransitioning());
    EXPECT(anim.settled);
    EXPECT(Near(anim.pauseMix, 1.0f));
    for (int i = 0; i < 6; ++i) {
        EXPECT(anim.bars[static_cast<size_t>(i)].height == 0.0f);
        EXPECT(anim.bars[static_cast<size_t>(i)].velocity == 0.0f);
    }

    // Resume expands smoothly from resting dots, rapid toggling stays bounded & finite.
    anim.Step(dt, true, pulse, stops);
    EXPECT(anim.IsTransitioning());
    EXPECT(anim.bars[0].height > 0.0f);
    for (int i = 0; i < 10; ++i) {
        const float prev = anim.bars[0].height;
        anim.Step(dt, (i % 2) == 0, pulse, stops);
        EXPECT(std::isfinite(anim.bars[0].height));
        EXPECT(std::fabs(anim.bars[0].height - prev) < 0.45f);
    }

    // Silence while playing settles cleanly below 0.02 within 0.50 s.
    WaveformCore::Animator silentAnim;
    silentAnim.Step(dt, true, pulse, stops);
    for (int i = 0; i < 6; ++i) {
        silentAnim.bars[static_cast<size_t>(i)].height = 0.85f;
        silentAnim.bars[static_cast<size_t>(i)].velocity = 0.0f;
    }
    for (int f = 0; f < 30; ++f) {
        silentAnim.Step(dt, true, zero, stops);
    }
    for (int i = 0; i < 6; ++i) {
        EXPECT(silentAnim.bars[static_cast<size_t>(i)].height < 0.02f);
    }
}

void TestGradientSynthesisPauseDimAndCrossfade() {
    const WaveformCore::GradientStops syn =
        WaveformCore::SynthesizeAnalogousGradient({0.20f, 0.65f, 0.95f});
    for (const auto& c : syn.stops) {
        EXPECT(std::isfinite(c.r) && std::isfinite(c.g) && std::isfinite(c.b));
        EXPECT(c.r >= 0.0f && c.r <= 1.0f);
        EXPECT(c.g >= 0.0f && c.g <= 1.0f);
        EXPECT(c.b >= 0.0f && c.b <= 1.0f);
    }
    const float diff01 = std::fabs(syn.stops[0].r - syn.stops[1].r) +
                         std::fabs(syn.stops[0].g - syn.stops[1].g) +
                         std::fabs(syn.stops[0].b - syn.stops[1].b);
    EXPECT(diff01 > 0.05f);

    const WaveformCore::GradientStops active = WaveformCore::ApplyPauseDim(syn, 0.0f);
    const WaveformCore::GradientStops dimmed = WaveformCore::ApplyPauseDim(syn, 1.0f);
    EXPECT(Near(active.stops[1].r, syn.stops[1].r));
    const float activeSpread = std::fabs(active.stops[0].b - active.stops[0].r);
    const float dimSpread = std::fabs(dimmed.stops[0].b - dimmed.stops[0].r);
    EXPECT(dimSpread < activeSpread);

    const WaveformCore::GradientStops a = {{{{1.0f, 0.2f, 0.2f}, {1.0f, 0.4f, 0.2f}, {1.0f, 0.6f, 0.2f}}}};
    const WaveformCore::GradientStops b = {{{{0.2f, 0.6f, 1.0f}, {0.3f, 0.4f, 1.0f}, {0.6f, 0.3f, 1.0f}}}};
    const float zero[6] = {};
    WaveformCore::Animator anim;
    anim.Step(0.016f, false, zero, a);
    EXPECT(!anim.IsTransitioning());

    anim.Step(0.016f, false, zero, b);
    EXPECT(anim.IsTransitioning());
    EXPECT(anim.currentStops.stops[0].r > 0.2f && anim.currentStops.stops[0].r < 1.0f);

    for (int f = 0; f < 120; ++f) {
        anim.Step(1.0f / 60.0f, false, zero, b);
    }
    EXPECT(!anim.IsTransitioning());
    EXPECT(Near(anim.currentStops.stops[0].r, b.stops[0].r, 0.003f));
    EXPECT(Near(anim.currentStops.stops[0].b, b.stops[0].b, 0.003f));
}

}  // namespace

int main() {
    RunTest("TestFftBandIsolationAndKickExpansiveness", TestFftBandIsolationAndKickExpansiveness);
    RunTest("TestTransientPunchAndLowVolumeConsistency", TestTransientPunchAndLowVolumeConsistency);
    RunTest("TestAppleLayoutAndWidthExpansion", TestAppleLayoutAndWidthExpansion);
    RunTest("TestAppleSpringRefreshParityAndPauseSettle", TestAppleSpringRefreshParityAndPauseSettle);
    RunTest("TestGradientSynthesisPauseDimAndCrossfade", TestGradientSynthesisPauseDimAndCrossfade);

    std::printf("\nSummary: %d/%d passed (%d assertions failed)\n", g_passed, g_testsTotal, g_failed);
    return g_failed == 0 ? 0 : 1;
}
