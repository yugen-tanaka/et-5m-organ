#include "et5m/UpperManual.hpp"

#include <algorithm>
#include <cmath>

namespace et5m::dsp {

namespace {

constexpr std::array<double, UpperManual::kNumSeats> kSeatCapFarads = {
    0.01e-6, // SEAT 1: Keys 1..9   (F2..C#3)
    0.03e-6, // SEAT 2: Keys 10..18 (D3..A#3)
    0.05e-6, // SEAT 3: Keys 19..27 (B3..G4)
    0.07e-6, // SEAT 4: Keys 28..36 (G#4..E5)
    0.10e-6, // SEAT 5: Keys 37..44 (F5..C6)
};

} // namespace

UpperManual::UpperManual() : filters_(32) {}

double UpperManual::solveKeyerOp(double vcap, double vbias, double& outVbExt, double& outIb) noexcept {
    const auto& p = kQgePnpNominal;
    constexpr double rBias = 7000.0;
    constexpr double rCol = 10000.0;
    double veb = 0.14;
    double vcb = -0.02;

    for (int it = 0; it < 120; ++it) {
        const auto gp = evalGpPnp(veb, vcb, p);
        const double veI = -gp.ie * p.re;
        const double vbI = veI - veb;
        const double vcI = vbI + vcb;
        const double f0 = (vbI - gp.ib * p.rb - vbias) / rBias - gp.ib;
        const double f1 = (vcI - gp.ic * p.rc - vcap) / rCol - gp.ic;
        if (f0 * f0 + f1 * f1 < 1.0e-24) {
            break;
        }
        // Analytical Jacobian using gp partials
        const double dieDveb = gp.dicDveb + gp.dibDveb;
        const double dieDvcb = gp.dicDvcb + gp.dibDvcb;

        const double dVbDveb = -dieDveb * p.re - 1.0 - gp.dibDveb * p.rb;
        const double dVbDvcb = -dieDvcb * p.re - gp.dibDvcb * p.rb;
        const double dVcDveb = -dieDveb * p.re - 1.0 - gp.dicDveb * p.rc;
        const double dVcDvcb = -dieDvcb * p.re + 1.0 - gp.dicDvcb * p.rc;

        const double j00 = dVbDveb / rBias - gp.dibDveb;
        const double j01 = dVbDvcb / rBias - gp.dibDvcb;
        const double j10 = dVcDveb / rCol - gp.dicDveb;
        const double j11 = dVcDvcb / rCol - gp.dicDvcb;

        const double det = j00 * j11 - j01 * j10;
        if (std::abs(det) < 1.0e-30) {
            break;
        }
        const double dVeb = (-f0 * j11 + f1 * j01) / det;
        const double dVcb = (-j00 * f1 + j10 * f0) / det;
        const double sc = std::min({
            1.0,
            0.03 / std::max(1.0e-12, std::abs(dVeb)),
            0.50 / std::max(1.0e-12, std::abs(dVcb)),
        });
        veb += sc * dVeb;
        vcb += sc * dVcb;
    }

    const auto gp = evalGpPnp(veb, vcb, p);
    const double veI = -gp.ie * p.re;
    const double vbI = veI - veb;
    const double vcI = vbI + vcb;
    outVbExt = vbI - gp.ib * p.rb;
    outIb = gp.ib;
    return vcI - gp.ic * p.rc;
}

double UpperManual::computeKeyerAcGain(double vcap, double vbias) noexcept {
    // Small-signal collector voltage gain |v_col_ac / v_tg_ac| across 250k input -> 100k output load
    constexpr double dv = 1.0e-4;
    double vbp = 0.0, vbm = 0.0, ibDummy = 0.0;
    const double vcp = solveKeyerOp(vcap, vbias + dv, vbp, ibDummy);
    const double vcm = solveKeyerOp(vcap, vbias - dv, vbm, ibDummy);
    const double di = (2.0 * dv) / 7000.0;
    const double zInNode = (vbp - vbm) / di;
    const double zVcIb = (vcp - vcm) / di;

    const double vcpp = solveKeyerOp(vcap + 1.0e-3, vbias, vbp, ibDummy);
    const double vcpm = solveKeyerOp(vcap - 1.0e-3, vbias, vbm, ibDummy);
    const double z22 = (vcpp - vcpm) / (2.0e-3 / 10000.0);

    constexpr double rIn = 250000.0;
    constexpr double rOut = 101400.0;
    return std::abs((zVcIb / (rIn + zInNode)) * (rOut / (rOut + z22)));
}

void UpperManual::buildKeyerLuts() noexcept {
    // 1. Solve shared 44-key bias bus DC voltage V_bias via bisection
    const double r3k = r3kTrimmerOhms_;
    constexpr double rMt = 170.0;
    const double rUp = 1000.0 + r3k;
    constexpr double rDn = 50.0 + (50.0 * rMt) / (50.0 + rMt);
    const double vTh = -12.0 * rDn / (rUp + rDn);
    const double rTh = (rUp * rDn) / (rUp + rDn);

    auto kcl = [&](double vb) noexcept {
        double vbExt = 0.0, ib = 0.0;
        (void)solveKeyerOp(0.0, vb, vbExt, ib);
        return (vb - vTh) / rTh - static_cast<double>(kNumKeys) * ib;
    };

    double lo = -2.0;
    double hi = -0.02;
    double fLo = kcl(lo);
    for (int it = 0; it < 48; ++it) {
        const double mid = 0.5 * (lo + hi);
        const double fMid = kcl(mid);
        if ((fLo <= 0.0 && fMid <= 0.0) || (fLo >= 0.0 && fMid >= 0.0)) {
            lo = mid;
            fLo = fMid;
        } else {
            hi = mid;
        }
        if (std::abs(hi - lo) < 1.0e-8) {
            break;
        }
    }
    vBias_ = 0.5 * (lo + hi);

    // 2. Populate 241-point collector DC and small-signal VCA gain LUTs for vcap in [-12, 0]
    for (std::size_t i = 0; i < kLutSize; ++i) {
        const double vcap = -12.0 + 12.0 * static_cast<double>(i) / static_cast<double>(kLutSize - 1);
        double vbDummy = 0.0, ibDummy = 0.0;
        vcLut_[i] = solveKeyerOp(vcap, vBias_, vbDummy, ibDummy);
        gcolLut_[i] = computeKeyerAcGain(vcap, vBias_);
    }

    // 3. Solve rest collector equilibrium vcapEq_ where OA91 + 10k collector reach DC balance at vBus=0
    double loEq = -0.05;
    double hiEq = 0.0;
    for (int it = 0; it < 30; ++it) {
        const double mid = 0.5 * (loEq + hiEq);
        const double vcNode = interpLut(vcLut_, mid);
        double iTot = (vcNode - mid) / 10000.0;
        if (mid < 0.0) {
            iTot += evalDiode(-mid, 450.0, kDoa91Nominal).current;
        }
        if (iTot > 0.0) {
            loEq = mid;
        } else {
            hiEq = mid;
        }
    }
    vcapEq_ = 0.5 * (loEq + hiEq);
    vcRest_ = interpLut(vcLut_, coupledChassisMode_ ? vcapEq_ : 0.0);
}

double UpperManual::interpLut(const std::array<double, kLutSize>& lut, double vcap) const noexcept {
    const double clamped = std::clamp(vcap, -12.0, 0.0);
    const double pos = (clamped + 12.0) * (static_cast<double>(kLutSize - 1) / 12.0);
    const std::size_t i0 = std::min<std::size_t>(kLutSize - 2, static_cast<std::size_t>(pos));
    const double frac = pos - static_cast<double>(i0);
    return lut[i0] + frac * (lut[i0 + 1] - lut[i0]);
}

void UpperManual::buildSingleStopFilter(uint8_t mask, FilterMna& mna) const noexcept {
    mna.clearNetlist(sampleRateOs_);

    // Node indices [0..34]
    constexpr int ncout0 = 0, ncout1 = 1, ncout2 = 2, ncout3 = 3, ncout4 = 4;
    constexpr int rmL0 = 5, rmL1 = 6, rmL2 = 7, rmL3 = 8, rmL4 = 9;
    constexpr int rmR1 = 10, rmR2 = 11, rmR3 = 12;
    constexpr int vio1 = 13, vio2 = 14;
    constexpr int dia1 = 15, dia2 = 16;
    constexpr int obo1 = 17, oboL = 18, obo2 = 19;
    constexpr int trp1 = 20, trpL = 21, trp2 = 22, trp3 = 23;
    constexpr int flt1 = 24, flt2 = 25, flt3 = 26;
    constexpr int sfBus = 27, preE = 28, preEi = 29, preB = 30, preBi = 31, preC = 32, preCi = 33, preOut = 34;

    // 5 SEAT inputs -> 100 kOhm -> Cout -> R.MIX left ladder
    const std::array<int, 5> ncoutNodes = {ncout0, ncout1, ncout2, ncout3, ncout4};
    const std::array<int, 5> rmlNodes = {rmL0, rmL1, rmL2, rmL3, rmL4};
    for (std::size_t s = 0; s < kNumSeats; ++s) {
        mna.addResistor(ncoutNodes[s], -1, 100.0e3);
        mna.setInputBranch(s, ncoutNodes[s], -1, 1.0 / 100.0e3);
        const double cOutVal = (!coupledChassisMode_ && s == 0) ? 0.05e-6 : kSeatCapFarads[s];
        mna.addCapacitor(ncoutNodes[s], rmlNodes[s], cOutVal);
    }

    // R.MIX symmetric 5-row ladder (rmR0 = rmL0, rmR4 = rmL4)
    mna.addResistor(rmL0, rmL1, 1.0e3);
    mna.addResistor(rmL1, rmL2, 1.0e3);
    mna.addResistor(rmL2, rmL3, 1.0e3);
    mna.addResistor(rmL3, rmL4, 1.0e3);
    mna.addResistor(rmL0, rmR1, 1.0e3);
    mna.addResistor(rmR1, rmR2, 1.0e3);
    mna.addResistor(rmR2, rmR3, 1.0e3);
    mna.addResistor(rmR3, rmL4, 1.0e3);
    for (int nd : {rmL1, rmL2, rmL3, rmR1, rmR2, rmR3, rmL4}) {
        mna.addResistor(nd, -1, 10.0e3);
    }

    auto swR = [&](uint8_t bit) noexcept -> double { return (mask & bit) ? 1.0e-3 : 100.0e6; };
    auto connectStop = [&](int stopNode, uint8_t bit, double voicingGain) noexcept {
        if (!hardwareVoicingBalance_) {
            mna.addResistor(stopNode, sfBus, swR(bit));
            return;
        }
        if ((mask & bit) != 0u) {
            // Preserve the virtual-ground load impedance seen by each filter while scaling its bus current
            // to match measured hardware tone-tablet level balance.
            constexpr double kUpperSfBusZ = 45.0;
            mna.addResistor(stopNode, -1, kUpperSfBusZ);
            mna.addVccs(sfBus, -1, stopNode, -1, -voicingGain / kUpperSfBusZ);
        } else {
            mna.addResistor(stopNode, -1, 100.0e6);
        }
    };

    // Hardware-matched inter-stop voicing gains (G4 = MIDI 67 steady RMS relative to FLUTE)
    constexpr double kGainViolin   = 0.268;
    constexpr double kGainDiapason = 1.864;
    constexpr double kGainOboe     = 0.0875;
    constexpr double kGainTrumpet  = 1.052;
    constexpr double kGainFlute    = 1.000;

    // 1. VIOLIN (tap rmR2)
    mna.addCapacitor(rmR2, vio1, 0.01e-6);
    mna.addResistor(vio1, vio2, 2.0e3);
    mna.addResistor(vio2, -1, 150.0e3);
    connectStop(vio2, kViolinBit, kGainViolin);

    // 2. DIAPASON (tap rmR1)
    mna.addResistor(rmR1, dia1, 10.0e3);
    mna.addCapacitor(dia1, -1, 0.3e-6);
    mna.addResistor(dia1, dia2, 5.0e3);
    connectStop(dia2, kDiapasonBit, kGainDiapason);

    // 3. OBOE (tap rmR1, 0.3 H + 50 ohm DCR)
    mna.addResistor(rmR1, obo1, 2.0e3);
    mna.addInductor(obo1, oboL, 0.3);
    mna.addResistor(oboL, -1, 50.0);
    mna.addCapacitor(obo1, -1, 0.05e-6);
    mna.addCapacitor(obo1, obo2, 0.1e-6);
    mna.addResistor(obo2, -1, 150.0e3);
    connectStop(obo2, kOboeBit, kGainOboe);

    // 4. TRUMPET (tap rmR1, 0.3 H + 50 ohm DCR)
    mna.addCapacitor(rmR1, trp1, 0.1e-6);
    mna.addInductor(trp1, trpL, 0.3);
    mna.addResistor(trpL, trp2, 50.0);
    mna.addResistor(trp2, -1, 500.0);
    mna.addResistor(trp2, trp3, 7.0e3);
    connectStop(trp3, kTrumpetBit, kGainTrumpet);

    // 5. FLUTE (tap rmR0 = rmL0)
    mna.addResistor(rmL0, flt1, 5.0e3);
    mna.addCapacitor(flt1, -1, 0.2e-6);
    mna.addResistor(flt1, flt2, 5.0e3);
    mna.addCapacitor(flt2, -1, 0.2e-6);
    mna.addResistor(flt2, flt3, 2.0e3);
    connectStop(flt3, kFluteBit, kGainFlute);

    // Common-Base Upper Preamp (2SB170)
    const auto& qOp = coupledChassisMode_
        ? spice_tables::kStage3UpperPreampCoupledOp
        : spice_tables::kStage2UpperPreampStandaloneOp;

    mna.addResistor(sfBus, -1, 500.0);
    mna.addCapacitor(sfBus, preE, 10.0e-6);
    mna.addResistor(preE, -1, 1.0e3);
    mna.addResistor(preB, -1, 10.0e3);
    mna.addCapacitor(preB, -1, 30.0e-6);
    mna.addResistor(preB, -1, 80.0e3);
    mna.addResistor(preC, -1, 8.0e3);

    mna.addResistor(preE, preEi, qOp.re);
    mna.addResistor(preB, preBi, qOp.rb);
    mna.addResistor(preC, preCi, qOp.rc);
    mna.addConductance(preBi, preEi, qOp.gpi);
    mna.addCapacitor(preBi, preEi, qOp.cpi);
    mna.addCapacitor(preBi, preCi, qOp.cmu);
    mna.addConductance(preCi, preEi, qOp.go);
    mna.addVccs(preCi, preEi, preBi, preEi, qOp.gm);

    if (coupledChassisMode_) {
        // Output open-circuit collector voltage V_oc; 0.15uF + Tremolo + 30k + Balance sit in Stage 3/5 Mixer
        mna.addResistor(preOut, -1, 1.0e6);
        mna.setOutputProbe(0, preC, -1);
    } else {
        // Standalone Stage 2 testbench: 0.15 uF -> 30 kOhm load
        mna.addCapacitor(preC, preOut, 0.15e-6);
        mna.addResistor(preOut, -1, 30.0e3);
        mna.setOutputProbe(0, preOut, -1);
    }

    mna.finalize();
}

void UpperManual::buildAllStopFilters() noexcept {
    for (uint8_t mask = 0; mask < 32; ++mask) {
        buildSingleStopFilter(mask, filters_[mask]);
    }
}

void UpperManual::prepare(double sampleRateOs,
                          bool coupledChassisMode,
                          double r3kTrimmerOhms,
                          double acGainScale,
                          bool hardwareVoicingBalance) noexcept {
    sampleRateOs_ = std::max(16000.0, sampleRateOs);
    coupledChassisMode_ = coupledChassisMode;
    r3kTrimmerOhms_ = std::clamp(r3kTrimmerOhms, 500.0, 2500.0);
    acGainScale_ = std::max(0.01, acGainScale);
    hardwareVoicingBalance_ = hardwareVoicingBalance;
    ctrlBlockSize_ = std::max(1, static_cast<int>(std::llround(0.0005 * sampleRateOs_)));
    xfadeTotalSamples_ = std::max(1, static_cast<int>(std::llround(0.008 * sampleRateOs_)));

    // 1st-order bilinear HPF for SEAT 1..5 Cin (255 kOhm input impedance)
    const double kWarp = 2.0 * sampleRateOs_;
    for (std::size_t s = 0; s < kNumSeats; ++s) {
        const double wc = 1.0 / (255000.0 * kSeatCapFarads[s]);
        hpfB0_[s] = kWarp / (kWarp + wc);
        hpfB1_[s] = -hpfB0_[s];
        hpfA1_[s] = (wc - kWarp) / (kWarp + wc);
    }

    buildKeyerLuts();
    buildAllStopFilters();
    reset();
}

void UpperManual::reset() noexcept {
    const double vRest = coupledChassisMode_ ? vcapEq_ : 0.0;
    const double vc0 = interpLut(vcLut_, vRest);
    const double g0 = coupledChassisMode_ ? 0.0 : interpLut(gcolLut_, vRest);
    vcRest_ = vc0;

    keyDown_.fill(false);
    vcap_.fill(vRest);
    hpfX1_.fill(0.0);
    hpfY1_.fill(0.0);
    ctrlCounter_ = 0;

    vcPrev_.fill(vc0);
    vcCurr_.fill(vc0);
    gcolPrev_.fill(g0);
    gcolCurr_.fill(g0);

    for (auto& f : filters_) {
        f.resetState();
    }
    activeMask_ = targetMask_;
    prevMask_ = targetMask_;
    xfadeSamplesRemaining_ = 0;
}

void UpperManual::setStops(bool violin, bool diapason, bool oboe, bool trumpet, bool flute) noexcept {
    uint8_t m = 0;
    if (violin) m |= kViolinBit;
    if (diapason) m |= kDiapasonBit;
    if (oboe) m |= kOboeBit;
    if (trumpet) m |= kTrumpetBit;
    if (flute) m |= kFluteBit;
    setStopMask(m);
}

void UpperManual::setStopMask(uint8_t mask) noexcept {
    const uint8_t masked = mask & 0x1Fu;
    if (masked != targetMask_) {
        prevMask_ = activeMask_;
        activeMask_ = masked;
        targetMask_ = masked;
        filters_[activeMask_].copyStateFrom(filters_[prevMask_]);
        xfadeSamplesRemaining_ = xfadeTotalSamples_;
    }
}

void UpperManual::setSustain(bool sustainOn, double wiper) noexcept {
    sustainOn_ = sustainOn;
    wiper_ = std::clamp(wiper, 0.01, 0.99);
}

void UpperManual::setKeyState(int midiNote, bool isDown) noexcept {
    if (midiNote < kFirstMidi || midiNote >= kFirstMidi + kNumKeys) {
        return;
    }
    keyDown_[static_cast<std::size_t>(midiNote - kFirstMidi)] = isDown;
}

void UpperManual::releaseAllKeys() noexcept {
    keyDown_.fill(false);
}

void UpperManual::stepSustainControlBlock() noexcept {
    constexpr double kC30 = 30.0e-6;
    const double dt = static_cast<double>(ctrlBlockSize_) / sampleRateOs_;

    const double vRest = coupledChassisMode_ ? vcapEq_ : 0.0;
    const double restThresh = vRest - 2.0e-4;

    // Track only active or decaying keys (idle keys settled at rest equilibrium)
    std::array<int, kNumKeys> activeIdx{};
    int nActive = 0;
    for (int k = 0; k < kNumKeys; ++k) {
        if (keyDown_[static_cast<std::size_t>(k)] || vcap_[static_cast<std::size_t>(k)] < restThresh) {
            activeIdx[static_cast<std::size_t>(nActive++)] = k;
        }
    }

    if (nActive == 0) {
        const double vc0 = interpLut(vcLut_, vRest);
        const double g0 = coupledChassisMode_ ? 0.0 : interpLut(gcolLut_, vRest);
        for (int k = 0; k < kNumKeys; ++k) {
            vcPrev_[static_cast<std::size_t>(k)] = vcCurr_[static_cast<std::size_t>(k)];
            gcolPrev_[static_cast<std::size_t>(k)] = gcolCurr_[static_cast<std::size_t>(k)];
            vcCurr_[static_cast<std::size_t>(k)] = vc0;
            gcolCurr_[static_cast<std::size_t>(k)] = g0;
        }
        return;
    }

    double vThBus = 0.0;
    double rThBus = 0.0;
    if (sustainOn_) {
        const double rTop = std::max(1.0, 5000.0 * (1.0 - wiper_));
        const double rBot = std::max(1.0, 5000.0 * wiper_) + 300.0;
        vThBus = -12.0 * rBot / (rTop + rBot);
        rThBus = (rTop * rBot) / (rTop + rBot);
    }

    auto computeDerivs = [&](const std::array<double, kNumKeys>& vcArr,
                             std::array<double, kNumKeys>& dvOut) noexcept {
        double vBus = vThBus;
        if (rThBus >= 1.0e-6) {
            double lo = -12.0;
            double hi = 0.0;
            vBus = 0.5 * (lo + hi);
            for (int it = 0; it < 12; ++it) {
                double iSum = 0.0;
                double gSum = 0.0;
                for (int idx = 0; idx < nActive; ++idx) {
                    const int k = activeIdx[static_cast<std::size_t>(idx)];
                    if (keyDown_[static_cast<std::size_t>(k)]) {
                        if (vBus > -11.82) {
                            const auto d = evalDiode(vBus - (-11.82), 300.0, kDoa91Nominal);
                            iSum += d.current;
                            gSum += d.dIdv;
                        }
                    } else {
                        const double vck = vcArr[static_cast<std::size_t>(k)];
                        if (vBus > vck) {
                            const auto d = evalDiode(vBus - vck, 450.0, kDoa91Nominal);
                            iSum += d.current;
                            gSum += d.dIdv;
                        }
                    }
                }
                const double f = vBus - (vThBus - rThBus * iSum);
                if (std::abs(f) < 1.0e-5) {
                    break;
                }
                if (f < 0.0) lo = vBus; else hi = vBus;
                const double df = 1.0 + rThBus * gSum;
                double vNext = vBus - f / df;
                if (!(vNext > lo && vNext < hi)) {
                    vNext = 0.5 * (lo + hi);
                }
                vBus = vNext;
            }
        }

        for (int idx = 0; idx < nActive; ++idx) {
            const int k = activeIdx[static_cast<std::size_t>(idx)];
            const double vck = vcArr[static_cast<std::size_t>(k)];
            const double vcNode = interpLut(vcLut_, vck);
            const double iCol = (vcNode - vck) / 10000.0;
            double iTot = iCol;
            if (keyDown_[static_cast<std::size_t>(k)]) {
                iTot += (-12.0 - vck) / 150.0;
            } else if (vBus > vck) {
                iTot += evalDiode(vBus - vck, 450.0, kDoa91Nominal).current;
            }
            dvOut[static_cast<std::size_t>(k)] = iTot / kC30;
        }
    };

    // RK2 midpoint integration
    std::array<double, kNumKeys> k1{};
    std::array<double, kNumKeys> vMid = vcap_;
    std::array<double, kNumKeys> k2{};
    computeDerivs(vcap_, k1);
    for (int idx = 0; idx < nActive; ++idx) {
        const int k = activeIdx[static_cast<std::size_t>(idx)];
        const auto ku = static_cast<std::size_t>(k);
        vMid[ku] = std::clamp(vcap_[ku] + 0.5 * dt * k1[ku], -12.0, 0.0);
    }
    computeDerivs(vMid, k2);
    for (int idx = 0; idx < nActive; ++idx) {
        const int k = activeIdx[static_cast<std::size_t>(idx)];
        const auto ku = static_cast<std::size_t>(k);
        vcap_[ku] = std::clamp(vcap_[ku] + dt * k2[ku], -12.0, 0.0);
        if (!keyDown_[ku] && vcap_[ku] >= restThresh) {
            vcap_[ku] = vRest;
        }
    }

    for (int k = 0; k < kNumKeys; ++k) {
        const auto ku = static_cast<std::size_t>(k);
        vcPrev_[ku] = vcCurr_[ku];
        gcolPrev_[ku] = gcolCurr_[ku];
        vcCurr_[ku] = interpLut(vcLut_, vcap_[ku]);
        double gVal = interpLut(gcolLut_, vcap_[ku]);
        if (coupledChassisMode_) {
            // Smoothly taper sub-threshold collector feedthrough near rest equilibrium to eliminate silent key bleed
            constexpr double kTaperSpan = 0.030;
            if (vcap_[ku] >= vRest) {
                gVal = 0.0;
            } else if (vcap_[ku] > vRest - kTaperSpan) {
                const double w = (vRest - vcap_[ku]) / kTaperSpan;
                gVal *= w * w * (3.0 - 2.0 * w);
            }
        }
        gcolCurr_[ku] = gVal;
    }
}

double UpperManual::processSample(const ToneGenerator& tg) noexcept {
    if (ctrlCounter_ <= 0) {
        stepSustainControlBlock();
        ctrlCounter_ = ctrlBlockSize_;
    }
    const double alpha = 1.0 - static_cast<double>(ctrlCounter_ - 1) / static_cast<double>(ctrlBlockSize_);
    --ctrlCounter_;

    const double vRest = coupledChassisMode_ ? vcapEq_ : 0.0;
    const double restThresh = vRest - 2.0e-4;
    std::array<double, kNumSeats> seatVolts{};
    for (int k = 0; k < kNumKeys; ++k) {
        const auto ku = static_cast<std::size_t>(k);
        const double g = gcolPrev_[ku] + alpha * (gcolCurr_[ku] - gcolPrev_[ku]);
        const double vc = vcPrev_[ku] + alpha * (vcCurr_[ku] - vcPrev_[ku]);
        if (!keyDown_[ku] && vcap_[ku] >= restThresh && std::abs(vc - vcPrev_[ku]) < 1.0e-9 && g <= 1.0e-12) {
            // Reset HPF memory cleanly when key is fully silent
            hpfX1_[ku] = 0.0;
            hpfY1_[ku] = 0.0;
            continue;
        }
        const int seat = keyToSeat(k);
        const auto su = static_cast<std::size_t>(seat);
        const double x = tg.samplePitch(kFirstMidi + k);
        const double yHpf = hpfB0_[su] * x + hpfB1_[su] * hpfX1_[ku] - hpfA1_[su] * hpfY1_[ku];
        hpfX1_[ku] = x;
        hpfY1_[ku] = yHpf;

        // Collector voltage driving 100k -> Cout[seat] -> R.MIX
        // Subtract quiescent collector bias vcRest_ so idle keys converge smoothly to 0 V without a cutoff step,
        // and apply acGainScale_ only to AC tone transmission rather than scaling physical keyer DC switching steps.
        const double vcAc = vc - vcRest_;
        seatVolts[su] += vcAc + (g * acGainScale_) * yHpf;
    }

    return processSeatInputs(seatVolts);
}

double UpperManual::processSeatInputs(const std::array<double, kNumSeats>& seatVolts) noexcept {
    Vec<5> u{};
    for (std::size_t s = 0; s < kNumSeats; ++s) {
        u[s] = seatVolts[s];
    }
    const double yAct = filters_[activeMask_].processSample(u)[0];
    if (xfadeSamplesRemaining_ > 0) {
        const double yPrev = filters_[prevMask_].processSample(u)[0];
        const double progress = 1.0 - static_cast<double>(xfadeSamplesRemaining_) / static_cast<double>(xfadeTotalSamples_);
        const double wAct = 0.5 * (1.0 - std::cos(3.14159265358979323846 * progress));
        --xfadeSamplesRemaining_;
        return yAct * wAct + yPrev * (1.0 - wAct);
    }
    return yAct;
}

double UpperManual::getKeyVcap(int keyIdx) const noexcept {
    if (keyIdx < 0 || keyIdx >= kNumKeys) {
        return 0.0;
    }
    return vcap_[static_cast<std::size_t>(keyIdx)];
}

double UpperManual::getKeyerGainAtVcap(double vcap) const noexcept {
    return interpLut(gcolLut_, vcap);
}

double UpperManual::getKeyerVcAtVcap(double vcap) const noexcept {
    return interpLut(vcLut_, vcap);
}

} // namespace et5m::dsp
