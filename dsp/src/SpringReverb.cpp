#include "et5m/SpringReverb.hpp"

#include <algorithm>
#include <cmath>

namespace et5m::dsp {

namespace {

constexpr std::array<double, 4> kApMs = {4.7, 6.1, 7.9, 11.3};
constexpr std::array<double, 4> kApGain = {0.72, 0.70, 0.68, 0.65};
constexpr std::array<double, 4> kFbMs = {37.0, 47.3, 59.1, 71.7};
constexpr std::array<double, 4> kFbGain = {0.58, 0.55, 0.52, 0.49};
constexpr double kPi = 3.1415926535897932384626433832795;

} // namespace

SpringReverb::SpringReverb()
    : apBuf_(4 * kMaxDelaySamples, 0.0),
      fbBuf_(4 * kMaxDelaySamples, 0.0) {}

void SpringReverb::buildDriverMna() noexcept {
    driverMna_.clearNetlist(sampleRateOs_);
    // Nodes: 0:vin, 1:g6t, 2:k6t, 3:p6t, 4:g16p, 5:k6p, 6:p6p, 7:brev, 8:p6pw, 9:rev_drv
    constexpr int vin = 0, g6t = 1, k6t = 2, p6t = 3, g16p = 4, k6p = 5, p6p = 6, brev = 7, p6pw = 8, revDrv = 9;

    driverMna_.addResistor(vin, -1, 1.0e-4);
    driverMna_.setInputBranch(0, vin, -1, 1.0 / 1.0e-4);

    driverMna_.addResistor(brev, -1, 5.0e3);
    driverMna_.addCapacitor(brev, -1, 10.0e-6);

    driverMna_.addCapacitor(vin, g6t, 0.01e-6);
    driverMna_.addResistor(g6t, -1, 100.0e3);
    driverMna_.addResistor(k6t, -1, 1.0e3);
    driverMna_.addResistor(p6t, -1, 100.0e3);

    // 6BM8 Triode
    const double gmT = spice_tables::kStage5Reverb6BM8TriodeGm;
    const double goT = spice_tables::kStage5Reverb6BM8TriodeGo;
    driverMna_.addConductance(p6t, k6t, goT + 1.0e-8);
    driverMna_.addVccs(p6t, k6t, g6t, k6t, gmT);
    // Tube capacitances (2.4p, 2.2p, 0.5p) are tiny; fold into coupling or keep exact 6 caps by omitting sub-pF parasitic caps
    // Wait: DriverMna has N_CAPS=6 -> we have brev(10u), vin->g6t(0.01u), p6t->g16p(0.01u), k6p(10u), p6p->brev(0.01u) = 5 caps!
    driverMna_.addCapacitor(p6t, g16p, 0.01e-6);
    driverMna_.addResistor(g16p, -1, 500.0e3);
    driverMna_.addResistor(k6p, -1, 500.0);
    driverMna_.addCapacitor(k6p, -1, 10.0e-6);

    // 6BM8 Pentode
    const double gmP = spice_tables::kStage5Reverb6BM8PentodeGm;
    const double goP = spice_tables::kStage5Reverb6BM8PentodeGo;
    const double gmG2 = spice_tables::kStage5Reverb6BM8PentodeGmG2;
    const double g2G1 = spice_tables::kStage5Reverb6BM8PentodeG2G1;
    const double g2G2 = spice_tables::kStage5Reverb6BM8PentodeG2G2;
    driverMna_.addConductance(p6p, k6p, goP + 1.0e-8);
    driverMna_.addVccs(p6p, k6p, g16p, k6p, gmP);
    driverMna_.addVccs(p6p, k6p, brev, k6p, gmG2);
    driverMna_.addConductance(brev, k6p, g2G2 + 1.0e-8);
    driverMna_.addVccs(brev, k6p, g16p, k6p, g2G1);
    driverMna_.addCapacitor(p6p, brev, 0.01e-6);

    // Coupled 12 H : 12 mH (k=0.99, R_p=180) transformer
    driverMna_.addResistor(p6p, p6pw, 180.0);
    driverMna_.addCoupledInductor(brev, p6pw, revDrv, -1, 12.0, 0.012, 0.99);
    driverMna_.addResistor(revDrv, -1, 8.0);

    driverMna_.setOutputProbe(0, revDrv, -1);
    driverMna_.finalize();
}

void SpringReverb::buildSumMna() noexcept {
    sumMna_.clearNetlist(sampleRateOs_);
    // Nodes: 0:hall_w, 1:sum_n, 2:g_next
    constexpr int hallW = 0, sumN = 1, gNext = 2;
    const double rHtTop = std::max(1.0, 50000.0 * (1.0 - appliedHallTone_));
    const double rHtBot = std::max(1.0, 50000.0 * appliedHallTone_);

    sumMna_.addResistor(hallW, -1, rHtTop);
    sumMna_.addResistor(hallW, -1, rHtBot);
    sumMna_.setInputBranch(1, hallW, -1, 1.0 / rHtTop); // Input 1 = tank_out

    sumMna_.addResistor(sumN, -1, 100.0e3);
    sumMna_.setInputBranch(0, sumN, -1, 1.0 / 100.0e3); // Input 0 = v_in dry
    sumMna_.addResistor(hallW, sumN, 1000.0);

    sumMna_.addCapacitor(sumN, gNext, 0.01e-6);
    sumMna_.addResistor(gNext, -1, 500.0e3);
    sumMna_.setOutputProbe(0, gNext, -1);
    sumMna_.finalize();
}

void SpringReverb::configureTankDelays() noexcept {
    for (std::size_t i = 0; i < 4; ++i) {
        apDelays_[i] = std::clamp(static_cast<int>(std::llround(kApMs[i] * 1.0e-3 * sampleRateOs_)),
                                  1,
                                  static_cast<int>(kMaxDelaySamples - 2));
        fbDelays_[i] = std::clamp(static_cast<int>(std::llround(kFbMs[i] * 1.0e-3 * sampleRateOs_)),
                                  2,
                                  static_cast<int>(kMaxDelaySamples - 2));
    }
    // 1st-order Butterworth lowpass at 3800 Hz via bilinear transform
    const double kWarp = 1.0 / std::tan(kPi * 3800.0 / sampleRateOs_);
    lpB0_ = 1.0 / (1.0 + kWarp);
    lpB1_ = lpB0_;
    lpA1_ = (1.0 - kWarp) / (1.0 + kWarp);
}

void SpringReverb::prepare(double sampleRateOs, bool standaloneSpiceTestMode) noexcept {
    sampleRateOs_ = std::max(16000.0, sampleRateOs);
    standaloneSpiceTestMode_ = standaloneSpiceTestMode;
    hallSmoothAlpha_ = 1.0 - std::exp(-1.0 / (0.015 * sampleRateOs_));
    smoothedHallTone_ = hallTone_;
    appliedHallTone_ = hallTone_;
    buildDriverMna();
    buildSumMna();
    configureTankDelays();
    reset();
}

void SpringReverb::reset() noexcept {
    smoothedHallTone_ = hallTone_;
    driverMna_.resetState();
    sumMna_.resetState();
    std::fill(apBuf_.begin(), apBuf_.end(), 0.0);
    std::fill(fbBuf_.begin(), fbBuf_.end(), 0.0);
    apPos_.fill(0);
    fbPos_.fill(0);
    fbLpState_.fill(0.0);
    fbPrevDelayOut_.fill(0.0);
}

void SpringReverb::setHallTone(double hall01) noexcept {
    hallTone_ = std::clamp(hall01, 0.0, 1.0);
}

double SpringReverb::processTank(double vRevDrv) noexcept {
    double y = vRevDrv;
    for (std::size_t i = 0; i < 4; ++i) {
        const std::size_t base = i * kMaxDelaySamples;
        const int d = apDelays_[i];
        int p = apPos_[i];
        int readPos = p - d;
        if (readPos < 0) readPos += static_cast<int>(kMaxDelaySamples);
        const double xd = apBuf_[base + static_cast<std::size_t>(readPos)];
        const double vk = y - kApGain[i] * xd;
        apBuf_[base + static_cast<std::size_t>(p)] = vk;
        y = kApGain[i] * vk + xd;
        if (++p >= static_cast<int>(kMaxDelaySamples)) p = 0;
        apPos_[i] = p;
    }

    double out = 0.0;
    for (std::size_t i = 0; i < 4; ++i) {
        const std::size_t base = i * kMaxDelaySamples;
        const int d = fbDelays_[i];
        int p = fbPos_[i];
        int readPos = p - d;
        if (readPos < 0) readPos += static_cast<int>(kMaxDelaySamples);
        const double xd = fbBuf_[base + static_cast<std::size_t>(readPos)];
        const double lp = lpB0_ * xd + lpB1_ * fbPrevDelayOut_[i] - lpA1_ * fbLpState_[i];
        fbPrevDelayOut_[i] = xd;
        fbLpState_[i] = lp;
        const double bufVal = y + kFbGain[i] * lp;
        fbBuf_[base + static_cast<std::size_t>(p)] = bufVal;
        out += bufVal;
        if (++p >= static_cast<int>(kMaxDelaySamples)) p = 0;
        fbPos_[i] = p;
    }
    return out * 0.28;
}

double SpringReverb::processSample(double vIn) noexcept {
    if (std::abs(hallTone_ - appliedHallTone_) > 1.0e-4) {
        appliedHallTone_ = hallTone_;
        if (standaloneSpiceTestMode_) {
            buildSumMna();
        }
    }

    const double vRevDrv = driverMna_.processSample({vIn})[0];

    if (standaloneSpiceTestMode_) {
        // Exact E_tank = 0.5 * v(rev_drv) matching the Stage 5 reverb driver SPICE reference
        const double vTankOut = 0.5 * vRevDrv;
        return sumMna_.processSample({vIn, vTankOut})[0];
    }

    // Musical organ integration: preserve dry 100k/(100k+500k) level (-1.58 dB) cleanly at hall=0
    // while keeping the dispersive spring tank continuously live and de-zippering hallTone smoothly.
    smoothedHallTone_ += hallSmoothAlpha_ * (hallTone_ - smoothedHallTone_);
    const double wet = processTank(vRevDrv);
    // 6BM8 triode+pentode+12H:12mH driver delivers ~+27 dB into the 8 ohm drive coil;
    // scale tank return by physical spring-tank electromechanical insertion loss (~-33 dB)
    // so hallTone = 1.0 reaches ~0 dB wet/dry at 1 kHz instead of +31.5 dB.
    constexpr double kSpringTankReturnScale = 0.022;
    return vIn * (500.0 / 600.0) + smoothedHallTone_ * kSpringTankReturnScale * wet;
}

} // namespace et5m::dsp
