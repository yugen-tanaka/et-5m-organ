#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "SpiceGoldenData.hpp"
#include "et5m/ET5MEngine.hpp"
#include "et5m/LowerManualAndMixer.hpp"
#include "et5m/MidiRouter.hpp"
#include "et5m/PedalManual.hpp"
#include "et5m/SpringReverb.hpp"
#include "et5m/ToneGenerator.hpp"
#include "et5m/TubeMainAmp.hpp"
#include "et5m/UpperManual.hpp"
#include "et5m/VibratoLfo.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <complex>
#include <vector>

using namespace et5m::dsp;
using namespace et5m::tests::golden;
using Catch::Matchers::WithinAbs;

static_assert(sizeof(ToneGenerator) < 16 * 1024, "ToneGenerator inline footprint must stay stack-safe");
static_assert(sizeof(UpperManual) < 32 * 1024, "UpperManual inline footprint must stay stack-safe");
static_assert(sizeof(LowerManualAndMixer) < 32 * 1024, "LowerManualAndMixer inline footprint must stay stack-safe");
static_assert(sizeof(SpringReverb) < 32 * 1024, "SpringReverb inline footprint must stay stack-safe");
static_assert(sizeof(ET5MEngine) < 128 * 1024, "ET5MEngine inline footprint must stay stack-safe");

namespace {

constexpr double kTwoPi = 6.28318530717958647692;

std::complex<double> measureSteadyToneGain(const std::vector<double>& y,
                                           double fHz,
                                           double fs,
                                           std::size_t skipSamples,
                                           double ampIn = 1.0) {
    const std::size_t nAvail = y.size() - skipSamples;
    const double cycles = std::floor(static_cast<double>(nAvail) * fHz / fs);
    const std::size_t nWin = std::max<std::size_t>(1, static_cast<std::size_t>(std::llround(cycles * fs / fHz)));
    double re = 0.0;
    double im = 0.0;
    for (std::size_t i = 0; i < nWin; ++i) {
        const double w = kTwoPi * fHz * static_cast<double>(skipSamples + i) / fs;
        const double v = y[skipSamples + i];
        re += v * std::sin(w);
        im += v * std::cos(w);
    }
    const double scale = 2.0 / (static_cast<double>(nWin) * ampIn);
    return {re * scale, im * scale};
}

double toDb(double mag) {
    return 20.0 * std::log10(std::max(mag, 1.0e-15));
}

std::vector<double> computeHarmonicRelDb(const std::array<double, ToneGenerator::kTableSize>& cyc, int maxH, double& outRms) {
    const std::size_t n = cyc.size();
    double sumSq = 0.0;
    for (double v : cyc) sumSq += v * v;
    outRms = std::sqrt(sumSq / static_cast<double>(n));

    std::vector<double> mags(static_cast<std::size_t>(maxH), 0.0);
    for (int h = 1; h <= maxH; ++h) {
        double re = 0.0, im = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            const double ang = kTwoPi * static_cast<double>(h) * static_cast<double>(i) / static_cast<double>(n);
            re += cyc[i] * std::cos(ang);
            im -= cyc[i] * std::sin(ang);
        }
        mags[static_cast<std::size_t>(h - 1)] = std::hypot(re, im) / (static_cast<double>(n) * 0.5);
    }
    const double h1 = std::max(mags[0], 1.0e-15);
    std::vector<double> db(static_cast<std::size_t>(maxH), 0.0);
    for (int h = 0; h < maxH; ++h) {
        db[static_cast<std::size_t>(h)] = 20.0 * std::log10(std::max(mags[static_cast<std::size_t>(h)], 1.0e-15) / h1);
    }
    return db;
}

} // namespace

TEST_CASE("Stage 1 ToneGenerator matches SPICE spectra and 1/3 pure-fifth tuning", "[stage1]") {
    ToneGenerator tg;
    tg.prepare(96000.0);
    tg.setTuning(440.0, true);

    // Pure fifth (1/3 divider) offset = -1.955 cents relative to 12-TET
    const double fG4Pure = tg.getPitchHz(67); // G4
    const double fG4Tet = 440.0 * std::pow(2.0, (67.0 - 69.0) / 12.0);
    const double centsDiff = 1200.0 * std::log2(fG4Pure / fG4Tet);
    REQUIRE_THAT(centsDiff, WithinAbs(-1.955000865, 1.0e-5));

    // Verify all 11 divider stages against SPICE golden harmonics and RMS
    for (std::size_t idx = 0; idx < 11; ++idx) {
        const auto& p = spice_tables::kStage1DividerParams[idx];
        const auto& g = kStage1Golden[idx];
        std::array<double, ToneGenerator::kTableSize> tab{};
        ToneGenerator::buildStageTable(p, g.fSpiceHz, 384000.0, tab);

        double rms = 0.0;
        const auto db = computeHarmonicRelDb(tab, 12, rms);
        const int maxH = std::min(12, std::max(2, static_cast<int>(20000.0 / g.fSpiceHz)));
        double mae = 0.0;
        for (int h = 1; h < maxH; ++h) {
            mae += std::abs(db[static_cast<std::size_t>(h)] - g.harmRelDb[static_cast<std::size_t>(h)]);
        }
        mae /= static_cast<double>(maxH - 1);
        const double rmsErrDb = std::abs(toDb(rms) - toDb(g.rmsVolts));

        INFO("Stage " << g.stageName << " MAE=" << mae << " dB, RMS err=" << rmsErrDb << " dB");
        REQUIRE(mae < 1.35);
        REQUIRE(rmsErrDb < 0.80);
    }
}

TEST_CASE("Stage 2 UpperManual filters match SPICE AC across stops and sustain ODE", "[stage2]") {
    constexpr double fs = 96000.0;
    UpperManual up;
    up.prepare(fs, false); // standalone -12 V testbench mode

    struct StopTestCase {
        const char* name;
        uint8_t mask;
    };
    const std::array<StopTestCase, 8> cases = {{
        {"VIOLIN", UpperManual::kViolinBit},
        {"DIAPASON", UpperManual::kDiapasonBit},
        {"OBOE", UpperManual::kOboeBit},
        {"TRUMPET", UpperManual::kTrumpetBit},
        {"FLUTE", UpperManual::kFluteBit},
        {"DIAPASON+FLUTE", UpperManual::kDiapasonBit | UpperManual::kFluteBit},
        {"VIO+OBO+TRP", UpperManual::kViolinBit | UpperManual::kOboeBit | UpperManual::kTrumpetBit},
        {"ALL_5_ON", 0x1F},
    }};

    for (std::size_t c = 0; c < cases.size(); ++c) {
        const auto& tc = cases[c];
        const auto& g = kUpperGolden[c];
        const std::array<std::pair<double, double>, 5> pts = {{
            {g.f100, g.db100},
            {g.f440, g.db440},
            {g.f919, g.db919},
            {g.f1599, g.db1599},
            {g.f3000, g.db3000},
        }};
        double mae = 0.0;
        for (const auto& [fHz, targetDb] : pts) {
            up.reset();
            up.setStopMask(tc.mask);
            // Burn 5ms crossfade if any, then run 100 ms
            const std::size_t nTot = static_cast<std::size_t>(0.12 * fs);
            std::vector<double> y(nTot, 0.0);
            for (std::size_t i = 0; i < nTot; ++i) {
                const double x = std::sin(kTwoPi * fHz * static_cast<double>(i) / fs);
                y[i] = up.processSeatInputs({x, 0.0, 0.0, 0.0, 0.0});
            }
            const auto H = measureSteadyToneGain(y, fHz, fs, static_cast<std::size_t>(0.06 * fs));
            const double err = std::abs(toDb(std::abs(H)) - targetDb);
            INFO(tc.name << " @ " << fHz << " Hz: C++=" << toDb(std::abs(H)) << " dB vs SPICE=" << targetDb << " dB");
            mae += err;
        }
        mae /= 5.0;
        INFO(tc.name << " mean AC err=" << mae << " dB");
        REQUIRE(mae < 0.35);
    }

    // Sustain bus physics: V_bias ~ -0.307 V, rapid OFF decay vs slow ON decay
    REQUIRE_THAT(up.getVbias(), WithinAbs(-0.3072, 0.005));

    ToneGenerator tg;
    tg.prepare(fs);

    auto measureReleaseDecay = [&](bool sustainOn, double wiper) {
        up.prepare(fs, true);
        up.setSustain(sustainOn, wiper);
        up.setKeyState(60, true);
        for (int i = 0; i < static_cast<int>(0.25 * fs); ++i) {
            tg.advanceAll(0.0);
            (void)up.processSample(tg);
        }
        const double vcapHold = up.getKeyVcap(60 - UpperManual::kFirstMidi);
        up.setKeyState(60, false);
        for (int i = 0; i < static_cast<int>(0.10 * fs); ++i) {
            tg.advanceAll(0.0);
            (void)up.processSample(tg);
        }
        const double vcapAfter100ms = up.getKeyVcap(60 - UpperManual::kFirstMidi);
        return std::pair<double, double>{vcapHold, vcapAfter100ms};
    };

    const auto [holdOff, relOff] = measureReleaseDecay(false, 0.99);
    const auto [holdOn, relOn] = measureReleaseDecay(true, 0.99);
    REQUIRE(holdOff < -11.0);
    REQUIRE(std::abs(relOff) < 0.35); // Rapid OA91 discharge < 0.35 V in 100 ms
    REQUIRE(holdOn < -11.0);
    REQUIRE(relOn < -7.5);            // Slow sustain decay retains > 7.5 V at 100 ms
}

TEST_CASE("Stage 3 LowerManualAndMixer matches SPICE AC, chord loading, and balance tilt", "[stage3]") {
    constexpr double fs = 96000.0;
    LowerManualAndMixer lm;
    lm.prepare(fs, 100000.0);

    // Test CELLO, HORN, DIAPASON, ALL_3_ON AC response (N=1, bal=0.50)
    const std::array<std::pair<const char*, uint8_t>, 4> stops = {{
        {"CELLO", LowerManualAndMixer::kCelloBit},
        {"HORN", LowerManualAndMixer::kHornBit},
        {"DIAPASON", LowerManualAndMixer::kDiapasonBit},
        {"ALL_3_ON", 0x07},
    }};
    for (std::size_t s = 0; s < stops.size(); ++s) {
        const auto& g = kLowerGolden[s];
        const std::array<std::pair<double, double>, 5> pts = {{
            {g.f100, g.db100},
            {g.f358, g.db358},
            {g.f440, g.db440},
            {g.f567, g.db567},
            {g.f1000, g.db1000},
        }};
        double mae = 0.0;
        for (const auto& [fHz, targetDb] : pts) {
            lm.reset();
            lm.setStopMask(stops[s].second);
            lm.setManualBalance(0.50);
            lm.setTremoloEnabled(false);
            const std::size_t nTot = static_cast<std::size_t>(0.12 * fs);
            std::vector<double> y(nTot, 0.0);
            for (std::size_t i = 0; i < nTot; ++i) {
                const double x = std::sin(kTwoPi * fHz * static_cast<double>(i) / fs);
                y[i] = lm.processBusInputs(x, 1, 0.0, 0.0);
            }
            const auto H = measureSteadyToneGain(y, fHz, fs, static_cast<std::size_t>(0.06 * fs));
            const double err = std::abs(toDb(std::abs(H)) - targetDb);
            INFO(stops[s].first << " @ " << fHz << " Hz: C++=" << toDb(std::abs(H)) << " dB vs SPICE=" << targetDb << " dB");
            mae += err;
        }
        mae /= 5.0;
        REQUIRE(mae < 0.60);
    }

    // Mechanical chord loading N=1 -> N=8 sag (~-6.39 dB on CELLO @ 100 Hz)
    auto measureCello100 = [&](int nKeys) {
        lm.reset();
        lm.setStopMask(LowerManualAndMixer::kCelloBit);
        const std::size_t nTot = static_cast<std::size_t>(0.12 * fs);
        std::vector<double> y(nTot, 0.0);
        for (std::size_t i = 0; i < nTot; ++i) {
            const double x = std::sin(kTwoPi * kLowerCelloN8Freq100 * static_cast<double>(i) / fs);
            y[i] = lm.processBusInputs(x, nKeys, 0.0, 0.0);
        }
        return toDb(std::abs(measureSteadyToneGain(y, kLowerCelloN8Freq100, fs, static_cast<std::size_t>(0.06 * fs))));
    };
    const double dbN1 = measureCello100(1);
    const double dbN8 = measureCello100(8);
    REQUIRE_THAT(dbN8 - dbN1, WithinAbs(kLowerCelloN8Db100 - kLowerGolden[0].db100, 0.35));

    // Manual balance +10.74 dB relative tilt (bal=0.02 vs 0.98) & 0.01 uF pole rolloff
    auto measureBal = [&](double bal, bool driveUpper, double fHz) {
        lm.reset();
        lm.setStopMask(LowerManualAndMixer::kDiapasonBit);
        lm.setManualBalance(bal);
        lm.setTremoloEnabled(false);
        const std::size_t nTot = static_cast<std::size_t>(0.12 * fs);
        std::vector<double> y(nTot, 0.0);
        for (std::size_t i = 0; i < nTot; ++i) {
            const double x = std::sin(kTwoPi * fHz * static_cast<double>(i) / fs);
            y[i] = lm.processBusInputs(driveUpper ? 0.0 : x, 1, driveUpper ? x : 0.0, 0.0);
        }
        return toDb(std::abs(measureSteadyToneGain(y, fHz, fs, static_cast<std::size_t>(0.06 * fs))));
    };
    const double lo02 = measureBal(0.02, false, 450.34);
    const double up02 = measureBal(0.02, true, 450.34);
    const double lo98 = measureBal(0.98, false, 450.34);
    const double up98 = measureBal(0.98, true, 450.34);
    const double relTilt = (up98 - lo98) - (up02 - lo02);
    const double expectedTilt = (kLowerBal98Up440 - kLowerBal98Lo440) - (kLowerBal02Up440 - kLowerBal02Lo440);
    REQUIRE_THAT(relTilt, WithinAbs(expectedTilt, 0.35));
}

TEST_CASE("Stage 4 PedalManual matches SPICE AC, Quint Mix -13.98 dB, Volume floor, and 2-note ducking", "[stage4]") {
    constexpr double fsPed = 48000.0;
    PedalManual ped;
    ped.prepare(fsPed, 250000.0);

    // AC transfer check via small-signal 2 mVp drive with key0 held
    const std::array<uint8_t, 3> stopMasks = {
        PedalManual::kBourdonBit,
        PedalManual::kTromboneBit,
        PedalManual::kBourdonBit | PedalManual::kTromboneBit,
    };
    for (std::size_t s = 0; s < 3; ++s) {
        const auto& g = kPedalGolden[s];
        const std::array<std::pair<double, double>, 3> pts = {{
            {g.f65, g.db65},
            {g.f131, g.db131},
            {g.f262, g.db262},
        }};
        for (const auto& [fHz, targetDb] : pts) {
            ped.reset();
            ped.setStopMask(stopMasks[s]);
            ped.setVolume(1.0);
            ped.setSustain(true, 0.35);
            const std::size_t nTot = static_cast<std::size_t>(1.10 * fsPed);
            std::vector<double> y(nTot, 0.0);
            constexpr double amp = 0.002;
            for (std::size_t i = 0; i < nTot; ++i) {
                const double x = amp * std::sin(kTwoPi * fHz * static_cast<double>(i) / fsPed);
                y[i] = ped.processTestDrive(x, 0.0, true);
            }
            const double gotDb = toDb(std::abs(measureSteadyToneGain(y, fHz, fsPed, static_cast<std::size_t>(0.90 * fsPed), amp)));
            INFO(g.combo << " @ " << fHz << " Hz: C++=" << gotDb << " dB vs SPICE=" << targetDb << " dB");
            REQUIRE_THAT(gotDb, WithinAbs(targetDb, 0.85));
        }
    }

    // Quint Mix exact -13.979 dB ratio
    auto measurePedalGain = [&](bool quintDrive, double vol) {
        ped.reset();
        ped.setStopMask(PedalManual::kBourdonBit | PedalManual::kTromboneBit);
        ped.setVolume(vol);
        ped.setSustain(true, 0.35);
        const std::size_t nTot = static_cast<std::size_t>(2.00 * fsPed);
        std::vector<double> y(nTot, 0.0);
        constexpr double amp = 0.005;
        for (std::size_t i = 0; i < nTot; ++i) {
            const double x = amp * std::sin(kTwoPi * kPedalGolden[2].f65 * static_cast<double>(i) / fsPed);
            y[i] = ped.processTestDrive(quintDrive ? 0.0 : x, quintDrive ? x : 0.0, true);
        }
        return toDb(std::abs(measureSteadyToneGain(y, kPedalGolden[2].f65, fsPed, static_cast<std::size_t>(1.80 * fsPed), amp)));
    };
    const double gFund = measurePedalGain(false, 1.0);
    const double gQuint = measurePedalGain(true, 1.0);
    REQUIRE_THAT(gQuint - gFund, WithinAbs(-13.9794, 0.15));

    // PEDAL VR 50k + 5k ground tail volume floor (~-19.77 dB)
    const double dbV99 = measurePedalGain(false, 0.99);
    const double dbV01 = measurePedalGain(false, 0.01);
    REQUIRE_THAT(dbV01 - dbV99, WithinAbs(kPedalVolFloorDb01 - kPedalVolFloorDb99, 0.35));

    // 2-note emitter-bus voice ducking check
    ToneGenerator tg;
    tg.prepare(fsPed);
    ped.reset();
    ped.setSustain(true, 0.35);
    ped.setKeyState(36, true);
    for (int i = 0; i < static_cast<int>(0.25 * fsPed); ++i) {
        tg.advanceAll(0.0);
        (void)ped.processSample(tg);
    }
    const double ke1 = ped.getKeVoltage();
    ped.setKeyState(36, false);
    for (int i = 0; i < static_cast<int>(0.15 * fsPed); ++i) {
        tg.advanceAll(0.0);
        (void)ped.processSample(tg);
    }
    const double keRelease = ped.getKeVoltage();
    ped.setKeyState(43, true);
    for (int i = 0; i < static_cast<int>(0.20 * fsPed); ++i) {
        tg.advanceAll(0.0);
        (void)ped.processSample(tg);
    }
    const double keDuck = ped.getKeVoltage();
    INFO("ke1=" << ke1 << " V, keRelease=" << keRelease << " V, keDuck=" << keDuck << " V");
    REQUIRE(ke1 < -1.10);
    REQUIRE(keRelease > ke1 + 0.03);
    REQUIRE(keDuck < keRelease - 0.03);
}

TEST_CASE("Stage 5 VibratoLfo, OA91x4 Tremolo, 6BM8 Reverb, and 7189 TubeMainAmp match SPICE", "[stage5]") {
    // 1. Vibrato LFO sweep (0, 25k, 50k VR)
    VibratoLfo lfo;
    lfo.prepare(96000.0);
    for (const auto& vp : kVibratoGolden) {
        lfo.setSpeedResistorOhms(vp.rVrOhms);
        // Settle 0.6 s at 2000 Hz
        for (int k = 0; k < 1200; ++k) {
            (void)lfo.stepLfoTick(2.0 + static_cast<double>(k) / VibratoLfo::kLfoRateHz);
        }
        std::vector<double> zcTimes;
        double prev = lfo.getCurrentVibW();
        double minV = prev, maxV = prev;
        constexpr int nMeas = 3000; // 1.5 s
        for (int k = 0; k < nMeas; ++k) {
            const double cur = lfo.stepLfoTick(2.6 + static_cast<double>(k) / VibratoLfo::kLfoRateHz);
            minV = std::min(minV, cur);
            maxV = std::max(maxV, cur);
            if (prev <= 0.0 && cur > 0.0) {
                const double frac = -prev / std::max(cur - prev, 1.0e-18);
                zcTimes.push_back((static_cast<double>(k) + frac) / VibratoLfo::kLfoRateHz);
            }
            prev = cur;
        }
        REQUIRE(zcTimes.size() >= 4);
        const double fMeas = static_cast<double>(zcTimes.size() - 1) / (zcTimes.back() - zcTimes.front());
        const double vpp = maxV - minV;
        INFO("R_vr=" << vp.rVrOhms << " f=" << fMeas << " Hz (SPICE " << vp.fLfoHz << "), Vpp=" << vpp << " (SPICE " << vp.vibVpp << ")");
        REQUIRE_THAT(fMeas, WithinAbs(vp.fLfoHz, 0.25));
        REQUIRE_THAT(vpp, WithinAbs(vp.vibVpp, 0.15));
    }

    // 2. Standalone OA91x4 Tremolo bridge (V_lfo = 1.15 V @ 7.8 Hz, Upper Flute carrier)
    auto measureTremolo = [&](bool bypassSw) {
        constexpr double fs = 48000.0;
        const int n = static_cast<int>(0.70 * fs);
        double xT0 = 0, xT1 = 0, xT2 = 0, vC15 = 0, vOutP = 0, vTb = 0, vLr = 0;
        std::vector<double> y(static_cast<std::size_t>(n), 0.0);
        for (int k = 0; k < n; ++k) {
            const double t = static_cast<double>(k) / fs;
            const double uPre = 0.120 * std::sin(kTwoPi * 391.0 * t)
                              + 0.050 * std::sin(kTwoPi * 782.0 * t)
                              + 0.018 * std::sin(kTwoPi * 1173.0 * t)
                              + 0.028 * std::sin(kTwoPi * 1564.0 * t);
            const double uLfo = 1.15 * std::sin(kTwoPi * 7.8 * t);
            double out = 0.0;
            LowerManualAndMixer::runStandaloneTremoloSample(xT0, xT1, xT2, vC15, vOutP, vTb, vLr, uPre, uLfo, bypassSw, fs, out);
            y[static_cast<std::size_t>(k)] = out;
        }
        // Simple 10 ms RMS envelope on [0.25..0.65 s] after 1st-order 150 Hz HPF
        double prevX = 0.0, prevY = 0.0;
        const double rc = 1.0 / (kTwoPi * 150.0);
        const double alphaHp = rc / (rc + 1.0 / fs);
        std::vector<double> hp(static_cast<std::size_t>(n), 0.0);
        for (int k = 0; k < n; ++k) {
            const double x = y[static_cast<std::size_t>(k)];
            prevY = alphaHp * (prevY + x - prevX);
            prevX = x;
            hp[static_cast<std::size_t>(k)] = prevY;
        }
        const int i0 = static_cast<int>(0.25 * fs);
        const int i1 = static_cast<int>(0.65 * fs);
        const int win = static_cast<int>(0.010 * fs);
        double minEnv = 1.0e9, maxEnv = 0.0;
        for (int s = i0; s + win <= i1; s += win / 2) {
            double sq = 0.0;
            for (int j = 0; j < win; ++j) {
                const double v = hp[static_cast<std::size_t>(s + j)];
                sq += v * v;
            }
            const double r = std::sqrt(sq / static_cast<double>(win));
            minEnv = std::min(minEnv, r);
            maxEnv = std::max(maxEnv, r);
        }
        return 20.0 * std::log10(maxEnv / std::max(minEnv, 1.0e-12));
    };
    const double modOn = measureTremolo(false);
    const double modBp = measureTremolo(true);
    REQUIRE_THAT(modOn, WithinAbs(kTremoloModDepthOnDb, 0.80));
    REQUIRE(modBp < 0.50);

    // 3. 6BM8 Spring Reverb Driver & HALL TONE AC verification
    {
        constexpr double fs = 96000.0;
        SpringReverb rev;
        rev.prepare(fs, true);
        const std::array<double, 3> halls = {0.05, 0.50, 0.95};
        for (std::size_t h = 0; h < 3; ++h) {
            rev.setHallTone(halls[h]);
            const auto& g = kReverbGolden[h];
            for (const auto& [fHz, targetDb] : std::array<std::pair<double, double>, 3>{{{100.0, g.db100}, {1000.0, g.db1k}, {5000.0, g.db5k}}}) {
                rev.reset();
                const std::size_t nTot = static_cast<std::size_t>(0.08 * fs);
                std::vector<double> y(nTot, 0.0);
                for (std::size_t i = 0; i < nTot; ++i) {
                    y[i] = rev.processSample(std::sin(kTwoPi * fHz * static_cast<double>(i) / fs));
                }
                const double gotDb = toDb(std::abs(measureSteadyToneGain(y, fHz, fs, static_cast<std::size_t>(0.04 * fs))));
                INFO(g.name << " @ " << fHz << " Hz: C++=" << gotDb << " dB vs SPICE=" << targetDb << " dB");
                REQUIRE_THAT(gotDb, WithinAbs(targetDb, 0.25));
            }
        }
    }

    // 4. TubeMainAmp 440 Hz Clean / Warm / Overdriven (96 kHz Newton vs SPICE) + CdS Expression span
    {
        constexpr double fs = 96000.0;
        TubeMainAmp amp;
        amp.prepare(fs, 20000.0, false);

        for (const auto& nl : kMainAmpNlGolden) {
            amp.reset();
            const std::size_t nTot = static_cast<std::size_t>(0.060 * fs);
            const std::size_t iStart = static_cast<std::size_t>(0.030 * fs);
            std::vector<double> y(nTot, 0.0);
            for (std::size_t i = 0; i < nTot; ++i) {
                y[i] = amp.processSample(nl.ampVp * std::sin(kTwoPi * 440.0 * static_cast<double>(i) / fs));
            }
            double sumSq = 0.0;
            for (std::size_t i = iStart; i < nTot; ++i) sumSq += y[i] * y[i];
            const double vrms = std::sqrt(sumSq / static_cast<double>(nTot - iStart));
            const double rmsErrDb = std::abs(toDb(vrms) - toDb(nl.vrmsOut));

            // Compute H1..H5 harmonics on steady [0.030..0.060s] (exact 13 cycles of 440 Hz ~ 29.545 ms)
            std::array<double, 5> hMags{};
            for (int h = 1; h <= 5; ++h) {
                const auto c = measureSteadyToneGain(y, 440.0 * static_cast<double>(h), fs, iStart, 1.0);
                hMags[static_cast<std::size_t>(h - 1)] = std::abs(c);
            }
            const double thdPct = 100.0 * std::sqrt(
                hMags[1] * hMags[1] + hMags[2] * hMags[2] + hMags[3] * hMags[3] + hMags[4] * hMags[4]) / hMags[0];

            INFO("Amp drive " << nl.ampVp * 1e3 << " mVp: Vrms=" << vrms << " (SPICE " << nl.vrmsOut << "), THD=" << thdPct << "% (SPICE " << nl.thdPct << "%)");
            REQUIRE(rmsErrDb < 0.25);
            REQUIRE_THAT(thdPct, WithinAbs(nl.thdPct, 0.65));
        }

        // CdS Expression span (5k vs 2M @ 1 kHz)
        auto measCdsGain = [&](double rCds, bool nfbOpen) {
            amp.prepare(fs, rCds, nfbOpen);
            const std::size_t nTot = static_cast<std::size_t>(0.05 * fs);
            std::vector<double> y(nTot, 0.0);
            for (std::size_t i = 0; i < nTot; ++i) {
                y[i] = amp.processSample(1.0e-3 * std::sin(kTwoPi * 1000.0 * static_cast<double>(i) / fs));
            }
            return toDb(std::abs(measureSteadyToneGain(y, 1000.0, fs, static_cast<std::size_t>(0.025 * fs), 1.0e-3)));
        };
        const double g5k = measCdsGain(5000.0, false);
        const double g2m = measCdsGain(2.0e6, false);
        const double gNfbOpen = measCdsGain(20000.0, true);
        const double g20k = measCdsGain(20000.0, false);
        REQUIRE_THAT(g5k - g2m, WithinAbs(kMainAmp5k1kDb - kMainAmp2M1kDb, 0.45));
        REQUIRE_THAT(gNfbOpen - g20k, WithinAbs(kMainAmpNfbOpen1kDb - kMainAmp20k1kDb, 0.35));
    }
}

TEST_CASE("ET5MEngine integrated polyphonic lifecycle, sample rates, and CPU benchmark", "[engine]") {
    for (double fs : {44100.0, 48000.0, 96000.0}) {
        ET5MEngine eng;
        eng.prepare(fs);
        EngineState st;
        st.vibratoOn = true;
        st.tremoloOn = true;
        st.upperSustain = true;
        st.pedalSustain = true;
        st.hallTone = 0.45;
        eng.setState(st);

        eng.noteOn(ManualTarget::Upper, 60);
        eng.noteOn(ManualTarget::Upper, 64);
        eng.noteOn(ManualTarget::Upper, 67);
        eng.noteOn(ManualTarget::Lower, 48);
        eng.noteOn(ManualTarget::Lower, 55);
        eng.noteOn(ManualTarget::Pedal, 36);

        std::array<float, 256> bufL{};
        std::array<float, 256> bufR{};
        const auto t0 = std::chrono::steady_clock::now();
        const int numBlocks = static_cast<int>(std::llround(fs / 256.0));
        double maxAbs = 0.0;
        bool allFinite = true;
        for (int b = 0; b < numBlocks; ++b) {
            eng.processBlock(bufL.data(), bufR.data(), 256);
            for (int i = 0; i < 256; ++i) {
                const float v = bufL[static_cast<std::size_t>(i)];
                allFinite = allFinite && std::isfinite(v);
                maxAbs = std::max(maxAbs, static_cast<double>(std::abs(v)));
            }
        }
        const auto t1 = std::chrono::steady_clock::now();
        REQUIRE(allFinite);
        const double elapsedSec = std::chrono::duration<double>(t1 - t0).count();
        INFO("fs=" << fs << " Hz, 1.0 s polyphonic render took " << elapsedSec << " s, peak=" << maxAbs);
        REQUIRE(maxAbs > 0.02);
        REQUIRE(maxAbs < 1.0);
        REQUIRE(elapsedSec < 0.65);
    }

    // MidiRouter split & channel routing check
    MidiRouter router;
    MidiRoutingConfig cfg;
    cfg.singleKeyboardSplit = true;
    cfg.pedalSplitTopMidi = 47;
    cfg.splitPointMidi = 60;
    router.setConfig(cfg);

    std::array<RoutedNote, 3> routed{};
    REQUIRE(router.routeNote(1, 36, routed) == 1);
    REQUIRE(routed[0].manual == ManualTarget::Pedal);
    REQUIRE(router.routeNote(1, 52, routed) == 1);
    REQUIRE(routed[0].manual == ManualTarget::Lower);
    REQUIRE(router.routeNote(1, 64, routed) == 1);
    REQUIRE(routed[0].manual == ManualTarget::Upper);
}

TEST_CASE("ET5MEngine calibration, silence bleed floor, toggle transient, and sustain tails", "[engine][calibration]") {
    constexpr double kFs = 48000.0;

    auto renderPeak = [&](const EngineState& st, ManualTarget man, std::initializer_list<int> notes) {
        ET5MEngine eng;
        eng.prepare(kFs);
        eng.setState(st);
        for (int n : notes) {
            eng.noteOn(man, n);
        }
        double pk = 0.0;
        for (int i = 0; i < 24000; ++i) {
            const double s = eng.processSample();
            if (i >= 4800) {
                pk = std::max(pk, std::abs(s));
            }
        }
        return pk;
    };

    EngineState dry;
    dry.activeStops.fill(false);
    dry.hallTone = 0.0;
    dry.masterVolume = 0.85;
    dry.expression = 1.0;

    {
        EngineState st = dry; st.activeStops[3] = true; // Upper Oboe 3-note
        REQUIRE(renderPeak(st, ManualTarget::Upper, {60, 64, 67}) < 0.70);
    }
    {
        EngineState st = dry; st.activeStops[2] = true; // Upper Violin 3-note (high natural crest factor)
        REQUIRE(renderPeak(st, ManualTarget::Upper, {60, 64, 67}) < 0.72);
    }
    {
        EngineState st = dry; st.activeStops[4] = true; // Upper Trumpet 6-note
        REQUIRE(renderPeak(st, ManualTarget::Upper, {60, 64, 67, 71, 74, 77}) < 0.65);
    }
    {
        EngineState st = dry; st.activeStops[6] = true; // Lower Cello 3-note
        REQUIRE(renderPeak(st, ManualTarget::Lower, {48, 52, 55}) < 0.70);
    }
    {
        EngineState st = dry; st.activeStops[7] = true; // Lower Horn 3-note
        REQUIRE(renderPeak(st, ManualTarget::Lower, {48, 52, 55}) < 0.65);
    }

    // Silence bleed floor post-release across all manuals (< -100 dBFS)
    {
        ET5MEngine eng;
        eng.prepare(kFs);
        EngineState st = dry;
        st.activeStops[3] = true;
        st.activeStops[6] = true;
        st.activeStops[8] = true;
        eng.setState(st);
        eng.noteOn(ManualTarget::Upper, 60);
        eng.noteOn(ManualTarget::Lower, 48);
        eng.noteOn(ManualTarget::Pedal, 36);
        for (int i = 0; i < 12000; ++i) {
            (void)eng.processSample();
        }
        eng.allNotesOff();
        for (int i = 0; i < 96000; ++i) {
            (void)eng.processSample();
        }
        double sq = 0.0;
        for (int i = 0; i < 24000; ++i) {
            const double s = eng.processSample();
            sq += s * s;
        }
        const double rms = std::sqrt(sq / 24000.0);
        REQUIRE(rms < 1.0e-5);
    }

    // Stop toggle crossfade preserves filter capacitor state without overshoot pop
    {
        ET5MEngine eng;
        eng.prepare(kFs);
        EngineState st = dry;
        st.activeStops[1] = true; // Upper Flute
        eng.setState(st);
        eng.noteOn(ManualTarget::Upper, 60);
        double prePk = 0.0;
        for (int i = 0; i < 24000; ++i) {
            const double s = eng.processSample();
            if (i >= 19200) prePk = std::max(prePk, std::abs(s));
        }
        st.activeStops[0] = true; // +Diapason
        st.activeStops[3] = true; // +Oboe
        eng.setState(st);
        double xfadePk = 0.0;
        for (int i = 0; i < 2400; ++i) {
            xfadePk = std::max(xfadePk, std::abs(eng.processSample()));
        }
        double postPk = 0.0;
        for (int i = 0; i < 4800; ++i) {
            postPk = std::max(postPk, std::abs(eng.processSample()));
        }
        REQUIRE(xfadePk <= std::max(prePk, postPk) * 1.15);
    }

    // Musical sustain decay curves for Upper (650 ms) and Pedal
    {
        auto checkSustainWindow = [&](bool isPedal, int windowStartSamples, double minDbRelToHold) {
            ET5MEngine eng;
            eng.prepare(kFs);
            EngineState st = dry;
            if (isPedal) {
                st.activeStops[8] = true;
                st.pedalSustain = true;
                eng.setState(st);
                eng.noteOn(ManualTarget::Pedal, 36);
            } else {
                st.activeStops[1] = true;
                st.upperSustain = true;
                st.sustainTimeMs = 650.0;
                eng.setState(st);
                eng.noteOn(ManualTarget::Upper, 69);
            }
            double holdSq = 0.0;
            for (int i = 0; i < 24000; ++i) {
                const double s = eng.processSample();
                if (i >= 19200) holdSq += s * s;
            }
            const double holdRms = std::sqrt(holdSq / 4800.0);
            eng.allNotesOff();
            for (int i = 0; i < windowStartSamples; ++i) {
                (void)eng.processSample();
            }
            double tailSq = 0.0;
            for (int i = 0; i < 4800; ++i) {
                const double s = eng.processSample();
                tailSq += s * s;
            }
            const double tailDb = 20.0 * std::log10((std::sqrt(tailSq / 4800.0) + 1.0e-12) / (holdRms + 1.0e-12));
            REQUIRE(tailDb > minDbRelToHold);
        };
        checkSustainWindow(false, 24000, -22.0); // Upper ~500..600ms tail stays clear
        checkSustainWindow(true,  19200, -15.0); // Pure-AC Pedal ~400..500ms tail stays clear (-12.8 dB measured)
    }

    // Upper FLUTE/DIAPASON onset/release thump freedom & zero late post-release idle-jump clicks across all 5 stops
    {
        for (int stop = 0; stop < 5; ++stop) {
            ET5MEngine eng;
            eng.prepare(kFs);
            EngineState st = dry;
            st.activeStops[static_cast<std::size_t>(stop)] = true;
            eng.setState(st);
            for (int i = 0; i < 4800; ++i) {
                (void)eng.processSample();
            }
            eng.noteOn(ManualTarget::Upper, 60);
            double atkPk = 0.0;
            double ssPk = 0.0;
            for (int i = 0; i < 24000; ++i) {
                const double v = std::abs(eng.processSample());
                if (i < 2400) {
                    atkPk = std::max(atkPk, v);
                } else if (i >= 14400) {
                    ssPk = std::max(ssPk, v);
                }
            }
            eng.noteOff(ManualTarget::Upper, 60);
            double relPk = 0.0;
            double midDecayPk = 0.0;
            double lateSilencePk = 0.0;
            for (int i = 0; i < 96000; ++i) {
                const double v = std::abs(eng.processSample());
                if (i < 4800) {
                    relPk = std::max(relPk, v);
                } else if (i >= 12000 && i < 36000) {
                    midDecayPk = std::max(midDecayPk, v);
                } else if (i >= 36000) {
                    lateSilencePk = std::max(lateSilencePk, v);
                }
            }
            INFO("Upper stop=" << stop << " atkPk=" << atkPk << " ssPk=" << ssPk
                 << " relPk=" << relPk << " midDecayPk=" << midDecayPk << " lateSilencePk=" << lateSilencePk);
            REQUIRE(ssPk > 5.0e-3);
            if (stop <= 1) {
                REQUIRE(atkPk <= ssPk * 2.0);
                REQUIRE(relPk <= ssPk * 1.5);
            }
            REQUIRE(midDecayPk < ssPk * 0.05);
            REQUIRE(lateSilencePk < 1.0e-4);
        }
    }

    // Hall Tone sweep smoothness & zero stale-buffer burst when turning up from 0.0
    {
        ET5MEngine eng;
        eng.prepare(kFs);
        EngineState st = dry;
        st.activeStops[1] = true; // Upper Flute
        st.hallTone = 0.0;
        eng.setState(st);
        eng.noteOn(ManualTarget::Upper, 67);

        double prev = 0.0;
        double maxWetSteadyDiff = 0.0;
        double maxBoundaryDiff = 0.0;
        for (int b = 0; b < 80; ++b) {
            if (b >= 15 && b < 40) st.hallTone = std::min(1.0, (b - 15) * 0.04);
            else if (b >= 40 && b < 55) st.hallTone = 1.0;
            else if (b >= 55) st.hallTone = std::max(0.0, 1.0 - (b - 55) * 0.04);
            eng.setState(st);
            for (int i = 0; i < 512; ++i) {
                const double s = eng.processSample();
                const double d = std::abs(s - prev);
                if (b >= 42 && b < 55) maxWetSteadyDiff = std::max(maxWetSteadyDiff, d);
                if (((b >= 15 && b < 40) || b >= 55) && i == 0) {
                    maxBoundaryDiff = std::max(maxBoundaryDiff, d);
                }
                prev = s;
            }
        }
        INFO("Hall sweep maxBoundaryDiff=" << maxBoundaryDiff << " vs maxWetSteadyDiff=" << maxWetSteadyDiff);
        REQUIRE(maxBoundaryDiff < 1.5 * maxWetSteadyDiff);

        // Stale-buffer check after note release and 1.5 s tank decay at hallTone = 0.0
        st.hallTone = 0.0;
        eng.setState(st);
        eng.noteOff(ManualTarget::Upper, 67);
        for (int i = 0; i < 72000; ++i) (void)eng.processSample();
        st.hallTone = 1.0;
        eng.setState(st);
        double burstPk = 0.0;
        for (int i = 0; i < 12000; ++i) burstPk = std::max(burstPk, std::abs(eng.processSample()));
        REQUIRE(burstPk < 1.0e-4);

        // Physical SpringReverb wet/dry ratio at 1 kHz (hallTone = 1.0, integrated mode)
        SpringReverb revDry, revWet;
        revDry.prepare(96000.0, false); revDry.setHallTone(0.0); revDry.reset();
        revWet.prepare(96000.0, false); revWet.setHallTone(1.0); revWet.reset();
        double sqDry = 0.0, sqWetOnly = 0.0;
        for (int i = 0; i < 96000; ++i) {
            const double x = std::sin(kTwoPi * 1000.0 * static_cast<double>(i) / 96000.0);
            const double yd = revDry.processSample(x);
            const double yw = revWet.processSample(x);
            if (i >= 48000) {
                sqDry += yd * yd;
                const double w = yw - yd;
                sqWetOnly += w * w;
            }
        }
        const double wetDryRatio = std::sqrt(sqWetOnly / std::max(sqDry, 1.0e-18));
        INFO("SpringReverb 1 kHz wet/dry ratio at hallTone=1.0: " << wetDryRatio);
        REQUIRE(wetDryRatio >= 0.5);
        REQUIRE(wetDryRatio <= 1.5);
    }

    // Hardware-matched inter-stop voicing balance (Upper G4, Lower G3, Pedal C2) & inter-manual parity
    {
        auto renderRmsDb = [&](const EngineState& st, ManualTarget man, int note) {
            ET5MEngine eng;
            eng.prepare(kFs);
            eng.setState(st);
            eng.noteOn(man, note);
            double sq = 0.0;
            constexpr int nStart = 12000;
            constexpr int nEnd = 36000;
            for (int i = 0; i < nEnd; ++i) {
                const double s = eng.processSample();
                if (i >= nStart) sq += s * s;
            }
            return toDb(std::sqrt(sq / static_cast<double>(nEnd - nStart)));
        };

        std::array<double, 5> uDb{};
        for (std::size_t i = 0; i < 5; ++i) {
            EngineState st = dry;
            st.activeStops[i] = true;
            uDb[i] = renderRmsDb(st, ManualTarget::Upper, 67);
        }
        REQUIRE(std::abs(uDb[3] - uDb[1]) < 5.5);
        REQUIRE_THAT(uDb[0] - uDb[1], WithinAbs(-1.31, 1.0)); // DIAPASON - FLUTE
        REQUIRE_THAT(uDb[2] - uDb[1], WithinAbs(-2.66, 1.0)); // VIOLIN - FLUTE
        REQUIRE_THAT(uDb[3] - uDb[1], WithinAbs(-3.89, 1.0)); // OBOE - FLUTE
        REQUIRE_THAT(uDb[4] - uDb[1], WithinAbs(+0.65, 1.0)); // TRUMPET - FLUTE

        std::array<double, 3> lDb{};
        for (std::size_t i = 0; i < 3; ++i) {
            EngineState st = dry;
            st.activeStops[5 + i] = true;
            lDb[i] = renderRmsDb(st, ManualTarget::Lower, 55);
        }
        REQUIRE_THAT(lDb[1] - lDb[0], WithinAbs(-4.21, 1.0)); // CELLO - DIAPASON
        REQUIRE_THAT(lDb[2] - lDb[0], WithinAbs(+0.08, 1.0)); // HORN - DIAPASON
        REQUIRE(std::abs(lDb[0] - uDb[1]) < 3.0);             // Inter-manual parity

        EngineState pSt = dry;
        pSt.activeStops[8] = true;
        const double pBourdonDb = renderRmsDb(pSt, ManualTarget::Pedal, 36);
        REQUIRE(std::abs(pBourdonDb - uDb[1]) < 3.5);         // Pedal-to-Upper parity
    }

    // Pure linear superposition, Pedal Trombone clean Hall Tone response, and polyphonic tutti headroom
    {
        auto renderStats = [&](const EngineState& st, std::initializer_list<std::pair<ManualTarget, int>> notes) {
            ET5MEngine eng;
            eng.prepare(kFs);
            eng.setState(st);
            for (const auto& [m, n] : notes) eng.noteOn(m, n);
            double atkPk = 0.0, ssPk = 0.0, sqSs = 0.0;
            bool allFinite = true;
            for (int i = 0; i < 48000; ++i) {
                const double s = eng.processSample();
                allFinite = allFinite && std::isfinite(s);
                const double a = std::abs(s);
                if (i < 12000) atkPk = std::max(atkPk, a);
                else { ssPk = std::max(ssPk, a); sqSs += s * s; }
            }
            struct Stats { double atkPk; double ssPk; double ssRms; bool finite; };
            return Stats{atkPk, ssPk, std::sqrt(sqSs / 36000.0), allFinite};
        };

        // 1. Pure linear superposition on Upper Flute 4-note chord (zero compressor pumping)
        EngineState stFlt = dry; stFlt.activeStops[1] = true;
        double sumSingleSq = 0.0;
        for (int n : {60, 64, 67, 72}) {
            const auto r = renderStats(stFlt, {{ManualTarget::Upper, n}});
            sumSingleSq += r.ssRms * r.ssRms;
        }
        const double expectedChordRmsDb = toDb(std::sqrt(sumSingleSq));
        const auto flt4Dry = renderStats(stFlt, {{ManualTarget::Upper, 60}, {ManualTarget::Upper, 64}, {ManualTarget::Upper, 67}, {ManualTarget::Upper, 72}});
        REQUIRE_THAT(toDb(flt4Dry.ssRms) - expectedChordRmsDb, WithinAbs(0.0, 0.5));
        REQUIRE(flt4Dry.ssPk < 0.45);

        // 2. Hall Tone 0.0 -> 1.0 on chords (clean boost < 4.0 dB, peak < 0.45)
        EngineState stFltWet = stFlt; stFltWet.hallTone = 1.0;
        const auto flt4Wet = renderStats(stFltWet, {{ManualTarget::Upper, 60}, {ManualTarget::Upper, 64}, {ManualTarget::Upper, 67}, {ManualTarget::Upper, 72}});
        REQUIRE(toDb(flt4Wet.ssRms / flt4Dry.ssRms) < 4.0);
        REQUIRE(flt4Wet.ssPk < 0.45);

        EngineState stObo = dry; stObo.activeStops[3] = true;
        const auto obo4Dry = renderStats(stObo, {{ManualTarget::Upper, 60}, {ManualTarget::Upper, 64}, {ManualTarget::Upper, 67}, {ManualTarget::Upper, 72}});
        EngineState stOboWet = stObo; stOboWet.hallTone = 1.0;
        const auto obo4Wet = renderStats(stOboWet, {{ManualTarget::Upper, 60}, {ManualTarget::Upper, 64}, {ManualTarget::Upper, 67}, {ManualTarget::Upper, 72}});
        REQUIRE(toDb(obo4Wet.ssRms / obo4Dry.ssRms) < 4.0);
        REQUIRE(obo4Wet.ssPk < 0.45);

        // 3. Pedal Trombone clean unclipped response across Hall Tone 0.0 -> 1.0
        EngineState stTrbDry = dry; stTrbDry.activeStops[9] = true;
        const auto trbDry = renderStats(stTrbDry, {{ManualTarget::Pedal, 36}});
        EngineState stTrbWet = stTrbDry; stTrbWet.hallTone = 1.0;
        const auto trbWet = renderStats(stTrbWet, {{ManualTarget::Pedal, 36}});
        REQUIRE(trbDry.atkPk < 0.50);
        REQUIRE(trbDry.ssPk < 0.15);
        REQUIRE(trbWet.atkPk < 0.50);
        REQUIRE(trbWet.ssPk < 0.15);
        REQUIRE(std::abs(toDb(trbWet.ssRms / trbDry.ssRms)) < 2.5);

        // 4. Extreme tutti (ALL_10_STOPS, 9 keys, hallTone=1.0, default masterVolume=0.85) stays purely linear < 0.98
        EngineState tutti = dry;
        tutti.activeStops.fill(true);
        tutti.hallTone = 1.0;
        const auto tuttiRes = renderStats(tutti, {
            {ManualTarget::Upper, 60}, {ManualTarget::Upper, 64}, {ManualTarget::Upper, 67}, {ManualTarget::Upper, 72},
            {ManualTarget::Lower, 48}, {ManualTarget::Lower, 52}, {ManualTarget::Lower, 55}, {ManualTarget::Lower, 60},
            {ManualTarget::Pedal, 36}
        });
        INFO("Extreme tutti atkPk=" << tuttiRes.atkPk << " ssPk=" << tuttiRes.ssPk);
        REQUIRE(tuttiRes.finite);
        REQUIRE(tuttiRes.atkPk < 0.98);
        REQUIRE(tuttiRes.ssPk < 0.90);
    }

    // REPEAT SPEED shifted hardware range (5.05..8.37 Hz) & Tremolo depth at MIN
    {
        auto measureLfoHz = [](double speed01) {
            VibratoLfo lfo;
            lfo.prepare(96000.0, 0.65);
            lfo.setSpeedNormalized(speed01);
            for (int i = 0; i < 57600; ++i) {
                double v = 0.0, fm = 0.0;
                lfo.processSample(true, v, fm);
            }
            double prev = 0.0;
            std::vector<double> zc;
            for (int i = 0; i < 192000; ++i) {
                double v = 0.0, fm = 0.0;
                lfo.processSample(true, v, fm);
                if (i > 0 && prev <= 0.0 && v > 0.0) {
                    const double frac = -prev / std::max(v - prev, 1.0e-18);
                    zc.push_back((static_cast<double>(i) + frac) / 96000.0);
                }
                prev = v;
            }
            REQUIRE(zc.size() >= 6);
            return static_cast<double>(zc.size() - 1) / (zc.back() - zc.front());
        };
        const double fMin = measureLfoHz(0.0);
        const double fMax = measureLfoHz(1.0);
        INFO("Hardware-scaled LFO fMin=" << fMin << " Hz, fMax=" << fMax << " Hz");
        REQUIRE(fMin >= 4.7);
        REQUIRE(fMin <= 5.4);
        REQUIRE(fMax >= 8.0);
        REQUIRE(fMax <= 8.8);

        ET5MEngine eng;
        eng.prepare(kFs);
        EngineState st = dry;
        st.activeStops[1] = true; // Upper Flute
        st.tremoloOn = true;
        st.repeatSpeed = 0.0;
        eng.setState(st);
        eng.noteOn(ManualTarget::Upper, 67);
        constexpr int nTot = 48000;
        constexpr int win = 480; // 10 ms RMS window
        double minEnv = 1.0e9;
        double maxEnv = 0.0;
        std::vector<double> y(nTot, 0.0);
        for (int i = 0; i < nTot; ++i) y[static_cast<std::size_t>(i)] = eng.processSample();
        for (int s = 14400; s + win <= nTot; s += win / 2) {
            double sq = 0.0;
            for (int j = 0; j < win; ++j) {
                const double v = y[static_cast<std::size_t>(s + j)];
                sq += v * v;
            }
            const double r = std::sqrt(sq / static_cast<double>(win));
            minEnv = std::min(minEnv, r);
            maxEnv = std::max(maxEnv, r);
        }
        const double amDepthDb = 20.0 * std::log10(maxEnv / std::max(minEnv, 1.0e-12));
        INFO("Tremolo AM depth at repeatSpeed=0.0: " << amDepthDb << " dB");
        REQUIRE(amDepthDb > 6.0);
    }
}
