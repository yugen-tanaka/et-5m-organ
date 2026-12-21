#include "et5m/LowerManualAndMixer.hpp"

#include <algorithm>
#include <cmath>

namespace et5m::dsp {

namespace {

constexpr double kLowerKeySourceR = 5905.0; // 1.905 kOhm Thevenin + 4 kOhm Lower isolation

} // namespace

LowerManualAndMixer::LowerManualAndMixer() : lowerFilters_(8) {}

void LowerManualAndMixer::buildSingleLowerFilter(uint8_t mask, LowerFilterMna& mna) const noexcept {
    mna.clearNetlist(sampleRateOs_);

    // Nodes [0..17]
    constexpr int lBus = 0, cel1 = 1, celL = 2, cel2 = 3, hrnL = 4, hrn1 = 5, hrn2 = 6;
    constexpr int dia1 = 7, dia2 = 8, dia3 = 9, lfBus = 10;
    constexpr int lB = 11, lBi = 12, lC = 13, lCi = 14, lE = 15, lEi = 16, lEw = 17;

    // Input bus (default N=1 key loading -> 1/5905 S, updated dynamically via Sherman-Morrison)
    mna.addResistor(lBus, -1, 2000.0);
    mna.addConductance(lBus, -1, 1.0 / kLowerKeySourceR);
    mna.setInputBranch(0, lBus, -1, 1.0 / kLowerKeySourceR);

    auto swR = [&](uint8_t bit) noexcept -> double { return (mask & bit) ? 1.0e-3 : 100.0e6; };
    auto connectStop = [&](int stopNode, uint8_t bit, double voicingGain) noexcept {
        if (!hardwareVoicingBalance_) {
            mna.addResistor(stopNode, lfBus, swR(bit));
            return;
        }
        if ((mask & bit) != 0u) {
            // Preserve Lower preamp input loading (500 ohm || ~7.7 kohm at alphaLower = 0.01)
            // while scaling each stop's injected bus current to hardware-measured balance.
            constexpr double kLowerLfBusZ = 470.0;
            mna.addResistor(stopNode, -1, kLowerLfBusZ);
            mna.addVccs(lfBus, -1, stopNode, -1, -voicingGain / kLowerLfBusZ);
        } else {
            mna.addResistor(stopNode, -1, 100.0e6);
        }
    };

    // Hardware-matched inter-stop voicing gains (G3 = MIDI 55 steady RMS relative to DIAPASON)
    constexpr double kGainCello    = 0.327;
    constexpr double kGainHorn     = 0.810;
    constexpr double kGainDiapason = 1.000;

    // 1. CELLO (0.8 H + 120 ohm || 0.2 uF)
    mna.addResistor(lBus, cel1, 3000.0);
    mna.addInductor(cel1, celL, 0.8);
    mna.addResistor(celL, -1, 120.0);
    mna.addCapacitor(cel1, -1, 0.2e-6);
    mna.addResistor(cel1, cel2, 5000.0);
    connectStop(cel2, kCelloBit, kGainCello);

    // 2. HORN (0.8 H + 120 ohm -> 0.1 uF -> 30k)
    mna.addInductor(lBus, hrnL, 0.8);
    mna.addResistor(hrnL, hrn1, 120.0);
    mna.addCapacitor(hrn1, -1, 0.1e-6);
    mna.addResistor(hrn1, hrn2, 30.0e3);
    connectStop(hrn2, kHornBit, kGainHorn);

    // 3. DIAPASON (5k -> 0.2u -> 5k -> 0.2u -> 2k)
    mna.addResistor(lBus, dia1, 5000.0);
    mna.addCapacitor(dia1, -1, 0.2e-6);
    mna.addResistor(dia1, dia2, 5000.0);
    mna.addCapacitor(dia2, -1, 0.2e-6);
    mna.addResistor(dia2, dia3, 2000.0);
    connectStop(dia3, kDiapasonBit, kGainDiapason);

    // Lower Preamp (2SB170A CE, coupled ps_pre = -7.76 V op, alpha_lo = 0.50)
    const auto& qLo = spice_tables::kStage3LowerPreampCoupledOp;
    mna.addResistor(lfBus, -1, 500.0);
    mna.addCapacitor(lfBus, lB, 10.0e-6);
    mna.addResistor(lB, -1, 80.0e3);
    mna.addResistor(lB, -1, 10.0e3);

    mna.addResistor(lE, lEi, qLo.re);
    mna.addResistor(lB, lBi, qLo.rb);
    mna.addResistor(lC, lCi, qLo.rc);
    mna.addConductance(lBi, lEi, qLo.gpi);
    mna.addCapacitor(lBi, lEi, qLo.cpi);
    mna.addCapacitor(lBi, lCi, qLo.cmu);
    mna.addConductance(lCi, lEi, qLo.go);
    mna.addVccs(lCi, lEi, lBi, lEi, qLo.gm);

    const double rLeTop = std::max(1.0, 1000.0 * (1.0 - alphaLower_));
    const double rLeBot = std::max(1.0, 1000.0 * alphaLower_);
    mna.addResistor(lE, lEw, rLeTop);
    mna.addResistor(lEw, -1, rLeBot);
    mna.addCapacitor(lEw, -1, 30.0e-6);
    mna.addResistor(lC, -1, 8.0e3);

    mna.setOutputProbe(0, lC, -1);
    mna.finalize();
}

void LowerManualAndMixer::buildLowerStopFilters() noexcept {
    appliedKeyCount_ = 1;
    for (uint8_t m = 0; m < 8; ++m) {
        buildSingleLowerFilter(m, lowerFilters_[m]);
    }
}

void LowerManualAndMixer::updateLowerChordLoading(int nKeys) noexcept {
    const int targetN = std::max(1, nKeys);
    if (targetN == appliedKeyCount_) {
        return;
    }
    const double deltaG = static_cast<double>(targetN - appliedKeyCount_) / kLowerKeySourceR;
    for (auto& f : lowerFilters_) {
        f.updateInputPortConductance(0, -1, deltaG);
    }
    appliedKeyCount_ = targetN;
}

void LowerManualAndMixer::rebuildMixerMatrix() noexcept {
    const double dt = 1.0 / sampleRateOs_;

    // 1. LFO transformer 3x3 Backward-Euler (15k + 3u || 55H/1.2k, K=0.985)
    constexpr double lp = 55.0, ls = 55.0, kOt = 0.985, rCu = 1200.0;
    const double mT = kOt * std::sqrt(lp * ls);
    Mat<3, 3> gT{};
    gT(0, 0) = 1.0 / 15.0e3; gT(0, 1) = 1.0;
    gT(1, 0) = -1.0;         gT(1, 1) = rCu;
    gT(2, 2) = rCu;

    Mat<3, 3> cT{};
    cT(0, 0) = 3.0e-6;
    cT(1, 1) = lp;  cT(1, 2) = -mT;
    cT(2, 1) = -mT; cT(2, 2) = ls;

    Mat<3, 3> mTBe{};
    for (std::size_t i = 0; i < 9; ++i) {
        cLfoDt_.data[i] = cT.data[i] / dt;
        mTBe.data[i] = cLfoDt_.data[i] + gT.data[i];
    }
    mLfoInv_ = invertMatrix<3>(mTBe);
    rLr_ = 1.0 / mLfoInv_(2, 2);

    // 2. Coupled Audio Tremolo Bridge + Manual Balance + Mixer Amp (16-node Backward-Euler)
    // Nodes: 0:vInUp, 1:vT, 2:vB, 3:balTop, 4:vInLo, 5:loAc, 6:balBot, 7:balW,
    //        8:mB, 9:mBi, 10:mE, 11:mEi, 12:mEw, 13:mC, 14:mCi, 15:mixOut
    constexpr int vInUp = 0, vT = 1, vB = 2, balTop = 3, vInLo = 4, loAc = 5, balBot = 6, balW = 7;
    constexpr int mB = 8, mBi = 9, mE = 10, mEi = 11, mEw = 12, mC = 13, mCi = 14, mixOut = 15;

    Mat<kMixNodes, kMixNodes> gM{};
    Mat<kMixNodes, kMixNodes> cM{};

    auto addG = [&](int a, int b, double g) noexcept {
        if (a >= 0) gM(static_cast<std::size_t>(a), static_cast<std::size_t>(a)) += g;
        if (b >= 0) gM(static_cast<std::size_t>(b), static_cast<std::size_t>(b)) += g;
        if (a >= 0 && b >= 0) {
            gM(static_cast<std::size_t>(a), static_cast<std::size_t>(b)) -= g;
            gM(static_cast<std::size_t>(b), static_cast<std::size_t>(a)) -= g;
        }
    };
    auto addR = [&](int a, int b, double r) noexcept { addG(a, b, 1.0 / r); };
    auto addC = [&](int a, int b, double cVal) noexcept {
        if (a >= 0) cM(static_cast<std::size_t>(a), static_cast<std::size_t>(a)) += cVal;
        if (b >= 0) cM(static_cast<std::size_t>(b), static_cast<std::size_t>(b)) += cVal;
        if (a >= 0 && b >= 0) {
            cM(static_cast<std::size_t>(a), static_cast<std::size_t>(b)) -= cVal;
            cM(static_cast<std::size_t>(b), static_cast<std::size_t>(a)) -= cVal;
        }
    };
    auto addVccs = [&](int outP, int outN, int inP, int inN, double gm) noexcept {
        gM(static_cast<std::size_t>(outP), static_cast<std::size_t>(inP)) += gm;
        gM(static_cast<std::size_t>(outP), static_cast<std::size_t>(inN)) -= gm;
        gM(static_cast<std::size_t>(outN), static_cast<std::size_t>(inP)) -= gm;
        gM(static_cast<std::size_t>(outN), static_cast<std::size_t>(inN)) += gm;
    };

    // Upper collector V_oc -> 8 kOhm -> 0.15 uF -> vT -> (bridge) -> vB -> 30 kOhm -> balTop
    addR(vInUp, -1, 8.0e3);
    addC(vInUp, vT, 0.15e-6);
    // Tiny leakage across vT <-> vB keeps matrix non-singular when bridge is off
    addG(vT, vB, 1.0e-8);
    addR(vB, balTop, 30.0e3);

    // Lower collector V_oc -> 8 kOhm -> 0.15 uF -> 80 kOhm -> balBot
    addR(vInLo, -1, 8.0e3);
    addC(vInLo, loAc, 0.15e-6);
    addR(loAc, balBot, 80.0e3);

    // 50K MANUAL BALANCE floating bridge + 0.01 uF pole
    const double rBalTop = std::max(1.0, 50000.0 * (1.0 - appliedBalance_));
    const double rBalBot = std::max(1.0, 50000.0 * appliedBalance_);
    addR(balTop, balW, rBalTop);
    addR(balW, balBot, rBalBot);
    addC(balW, -1, 0.01e-6);
    addR(balW, -1, 100.0e6);

    // Mixer Amp (2SB170A CE, alpha_mix = 0.50)
    const auto& qMix = spice_tables::kStage3MixerPreampCoupledOp;
    addC(balW, mB, 10.0e-6);
    addR(mB, -1, 80.0e3);
    addR(mB, -1, 10.0e3);
    addR(mE, mEi, qMix.re);
    addR(mB, mBi, qMix.rb);
    addR(mC, mCi, qMix.rc);
    addG(mBi, mEi, qMix.gpi);
    addC(mBi, mEi, qMix.cpi);
    addC(mBi, mCi, qMix.cmu);
    addG(mCi, mEi, qMix.go);
    addVccs(mCi, mEi, mBi, mEi, qMix.gm);
    const double rMeTop = std::max(1.0, 1000.0 * (1.0 - alphaMixer_));
    const double rMeBot = std::max(1.0, 1000.0 * alphaMixer_);
    addR(mE, mEw, rMeTop);
    addR(mEw, -1, rMeBot);
    addC(mEw, -1, 30.0e-6);
    addR(mC, -1, 8.0e3);
    addC(mC, mixOut, 0.15e-6);
    addR(mixOut, -1, rMixLoadOhms_);
    (void)0;

    Mat<kMixNodes, kMixNodes> mBe{};
    for (std::size_t i = 0; i < kMixNodes * kMixNodes; ++i) {
        cMixDt_.data[i] = cM.data[i] / dt;
        mBe.data[i] = cMixDt_.data[i] + gM.data[i];
    }
    mMixInv_ = invertMatrix<kMixNodes>(mBe);
    rTb_ = mMixInv_(vT, vT) + mMixInv_(vB, vB) - 2.0 * mMixInv_(vT, vB);
    for (std::size_t r = 0; r < kMixNodes; ++r) {
        kVecTb_[r] = mMixInv_(r, vT) - mMixInv_(r, vB);
    }

    numCmixDtNz_ = 0;
    std::array<bool, kMixNodes> rhsAct{};
    rhsAct[0] = true;
    rhsAct[4] = true;
    for (std::size_t r = 0; r < kMixNodes; ++r) {
        for (std::size_t c = 0; c < kMixNodes; ++c) {
            const double val = cMixDt_(r, c);
            if (std::abs(val) > 1.0e-30 && numCmixDtNz_ < cMixDtNz_.size()) {
                cMixDtNz_[numCmixDtNz_++] = SparseEntry{static_cast<uint8_t>(r), static_cast<uint8_t>(c), val};
                rhsAct[r] = true;
            }
        }
    }
    numActiveMixRhs_ = 0;
    for (std::size_t r = 0; r < kMixNodes; ++r) {
        if (rhsAct[r]) {
            activeMixRhs_[numActiveMixRhs_++] = static_cast<uint8_t>(r);
        }
    }
}

void LowerManualAndMixer::prepare(double sampleRateOs,
                                  double rMixLoadOhms,
                                  double alphaLower,
                                  double alphaMixer,
                                  bool hardwareVoicingBalance) noexcept {
    sampleRateOs_ = std::max(16000.0, sampleRateOs);
    rMixLoadOhms_ = std::max(1000.0, rMixLoadOhms);
    alphaLower_ = std::clamp(alphaLower, 0.005, 0.995);
    alphaMixer_ = std::clamp(alphaMixer, 0.005, 0.995);
    hardwareVoicingBalance_ = hardwareVoicingBalance;
    xfadeTotal_ = std::max(1, static_cast<int>(std::llround(0.008 * sampleRateOs_)));
    buildLowerStopFilters();
    appliedBalance_ = balance_;
    rebuildMixerMatrix();
    reset();
}

void LowerManualAndMixer::reset() noexcept {
    keyDown_.fill(false);
    activeKeyCount_ = 0;
    updateLowerChordLoading(1);
    for (auto& f : lowerFilters_) {
        f.resetState();
    }
    activeMask_ = targetMask_;
    prevMask_ = targetMask_;
    xfadeRemaining_ = 0;
    xLfo_.fill(0.0);
    xMix_.fill(0.0);
    vTb_ = 0.0;
    vLr_ = 0.0;
    tremoloMix_ = tremoloEnabled_ ? 1.0 : 0.0;
}

void LowerManualAndMixer::setStops(bool cello, bool horn, bool diapason) noexcept {
    uint8_t m = 0;
    if (cello) m |= kCelloBit;
    if (horn) m |= kHornBit;
    if (diapason) m |= kDiapasonBit;
    setStopMask(m);
}

void LowerManualAndMixer::setStopMask(uint8_t mask) noexcept {
    const uint8_t masked = mask & 0x07u;
    if (masked != targetMask_) {
        prevMask_ = activeMask_;
        activeMask_ = masked;
        targetMask_ = masked;
        lowerFilters_[activeMask_].copyStateFrom(lowerFilters_[prevMask_]);
        xfadeRemaining_ = xfadeTotal_;
    }
}

void LowerManualAndMixer::setManualBalance(double bal01) noexcept {
    balance_ = std::clamp(bal01, 0.02, 0.98);
}

void LowerManualAndMixer::setTremoloEnabled(bool enabled) noexcept {
    tremoloEnabled_ = enabled;
}

void LowerManualAndMixer::setKeyState(int midiNote, bool isDown) noexcept {
    if (midiNote < kFirstMidi || midiNote >= kFirstMidi + kNumKeys) {
        return;
    }
    const auto idx = static_cast<std::size_t>(midiNote - kFirstMidi);
    if (keyDown_[idx] != isDown) {
        keyDown_[idx] = isDown;
        activeKeyCount_ += isDown ? 1 : -1;
        activeKeyCount_ = std::max(0, activeKeyCount_);
    }
}

void LowerManualAndMixer::releaseAllKeys() noexcept {
    keyDown_.fill(false);
    activeKeyCount_ = 0;
}

double LowerManualAndMixer::processLowerFilter(double lBusDriveVolts, int nKeys) noexcept {
    updateLowerChordLoading(nKeys);
    const Vec<1> u = {lBusDriveVolts};
    const double yAct = lowerFilters_[activeMask_].processSample(u)[0];
    if (xfadeRemaining_ > 0) {
        const double yPrev = lowerFilters_[prevMask_].processSample(u)[0];
        const double progress = 1.0 - static_cast<double>(xfadeRemaining_) / static_cast<double>(xfadeTotal_);
        const double wAct = 0.5 * (1.0 - std::cos(3.14159265358979323846 * progress));
        --xfadeRemaining_;
        return yAct * wAct + yPrev * (1.0 - wAct);
    }
    return yAct;
}

double LowerManualAndMixer::processMixerAndTremolo(double lowerVoc, double upperVoc, double vibLfoVolts) noexcept {
    if (std::abs(balance_ - appliedBalance_) > 5.0e-4) {
        appliedBalance_ = balance_;
        rebuildMixerMatrix();
    }

    // Smooth Tremolo bypass crossfade (~5 ms)
    const double targetT = tremoloEnabled_ ? 1.0 : 0.0;
    const double stepT = 1.0 / static_cast<double>(xfadeTotal_);
    if (tremoloMix_ < targetT) {
        tremoloMix_ = std::min(targetT, tremoloMix_ + stepT);
    } else if (tremoloMix_ > targetT) {
        tremoloMix_ = std::max(targetT, tremoloMix_ - stepT);
    }

    // 1. LFO xformer step -> v_lr_oc
    Vec<3> rhsT{};
    for (std::size_t r = 0; r < 3; ++r) {
        rhsT[r] = cLfoDt_(r, 0) * xLfo_[0] + cLfoDt_(r, 1) * xLfo_[1] + cLfoDt_(r, 2) * xLfo_[2];
    }
    rhsT[0] += vibLfoVolts / 15000.0;

    Vec<3> xT0{};
    for (std::size_t r = 0; r < 3; ++r) {
        xT0[r] = mLfoInv_(r, 0) * rhsT[0] + mLfoInv_(r, 1) * rhsT[1] + mLfoInv_(r, 2) * rhsT[2];
    }
    const double vLrOc = xT0[2] * rLr_;

    // 2. Audio open-circuit voltages (sparse RHS multiply)
    Vec<kMixNodes> rhsA{};
    for (std::size_t k = 0; k < numCmixDtNz_; ++k) {
        const auto& e = cMixDtNz_[k];
        rhsA[e.row] += e.val * xMix_[e.col];
    }
    rhsA[0] += upperVoc / 8.0e3;
    rhsA[4] += lowerVoc / 8.0e3;

    Vec<kMixNodes> xAOc{};
    for (std::size_t idx = 0; idx < numActiveMixRhs_; ++idx) {
        const std::size_t c = activeMixRhs_[idx];
        const double rVal = rhsA[c];
        for (std::size_t r = 0; r < kMixNodes; ++r) {
            xAOc[r] += mMixInv_(r, c) * rVal;
        }
    }
    const double vTbOc = xAOc[1] - xAOc[2];

    // 3. Coupled 2-port OA91x4 bridge Newton solver vs bypass
    double iTb = 0.0;
    if (tremoloMix_ < 1.0e-6) {
        // Bypass switch closed (short vT <-> vB): i_tb = v_tb_oc / r_tb
        iTb = vTbOc / std::max(rTb_, 1.0e-9);
        vTb_ = 0.0;
        vLr_ = vLrOc;
    } else {
        double iBridge = 0.0;
        for (int it = 0; it < 12; ++it) {
            const auto dP = evalDiode(0.5 * (vLr_ + vTb_), 0.0, kDoa91Nominal);
            const auto dM = evalDiode(0.5 * (vLr_ - vTb_), 0.0, kDoa91Nominal);
            iBridge = dP.current - dM.current;
            const double f1 = vTb_ - vTbOc + rTb_ * iBridge;
            const double f2 = vLr_ - vLrOc + rLr_ * (dP.current + dM.current);
            if (std::abs(f1) < 1.0e-8 && std::abs(f2) < 1.0e-8) {
                break;
            }
            const double gp = 0.5 * dP.dIdv;
            const double gm = 0.5 * dM.dIdv;
            const double j00 = 1.0 + rTb_ * (gp + gm);
            const double j01 = rTb_ * (gp - gm);
            const double j10 = rLr_ * (gp - gm);
            const double j11 = 1.0 + rLr_ * (gp + gm);
            const double det = j00 * j11 - j01 * j10;
            if (std::abs(det) < 1.0e-30) {
                break;
            }
            const double dVtb = (-f1 * j11 + f2 * j01) / det;
            const double dVlr = (-j00 * f2 + j10 * f1) / det;
            const double sc = std::min(1.0, 0.05 / std::max({1.0e-12, std::abs(dVtb), std::abs(dVlr)}));
            vTb_ += sc * dVtb;
            vLr_ += sc * dVlr;
        }
        const double iBypass = vTbOc / std::max(rTb_, 1.0e-9);
        iTb = tremoloMix_ * iBridge + (1.0 - tremoloMix_) * iBypass;
    }

    for (std::size_t r = 0; r < 3; ++r) {
        xLfo_[r] = xT0[r] - mLfoInv_(r, 2) * vLr_;
    }
    for (std::size_t r = 0; r < kMixNodes; ++r) {
        xMix_[r] = xAOc[r] - kVecTb_[r] * iTb;
    }
    return xMix_[15];
}

double LowerManualAndMixer::processSample(const ToneGenerator& tg, double upperVoc, double vibLfoVolts) noexcept {
    double lBusSum = 0.0;
    for (int k = 0; k < kNumKeys; ++k) {
        if (keyDown_[static_cast<std::size_t>(k)]) {
            lBusSum += tg.samplePitch(kFirstMidi + k);
        }
    }
    const double lowerVoc = processLowerFilter(lBusSum, activeKeyCount_);
    return processMixerAndTremolo(lowerVoc, upperVoc, vibLfoVolts);
}

double LowerManualAndMixer::processBusInputs(double lowerBusDriveVolts,
                                             int forcedNumKeys,
                                             double upperVoc,
                                             double vibLfoVolts) noexcept {
    const double lowerVoc = processLowerFilter(lowerBusDriveVolts, forcedNumKeys);
    return processMixerAndTremolo(lowerVoc, upperVoc, vibLfoVolts);
}

void LowerManualAndMixer::runStandaloneTremoloSample(double& xT0,
                                                     double& xT1,
                                                     double& xT2,
                                                     double& vC15Prev,
                                                     double& vOutPrev,
                                                     double& vTb,
                                                     double& vLr,
                                                     double uPre,
                                                     double uLfo,
                                                     bool bypassSw,
                                                     double sampleRate,
                                                     double& outV) noexcept {
    const double dt = 1.0 / sampleRate;
    constexpr double lp = 55.0, ls = 55.0, kOt = 0.985, rCu = 1200.0;
    const double mT = kOt * std::sqrt(lp * ls);
    Mat<3, 3> gT{};
    gT(0, 0) = 1.0 / 15.0e3; gT(0, 1) = 1.0;
    gT(1, 0) = -1.0;         gT(1, 1) = rCu;
    gT(2, 2) = rCu;
    Mat<3, 3> cT{};
    cT(0, 0) = 3.0e-6;
    cT(1, 1) = lp;  cT(1, 2) = -mT;
    cT(2, 1) = -mT; cT(2, 2) = ls;
    Mat<3, 3> cTDt{}, mTBe{};
    for (std::size_t i = 0; i < 9; ++i) {
        cTDt.data[i] = cT.data[i] / dt;
        mTBe.data[i] = cTDt.data[i] + gT.data[i];
    }
    const Mat<3, 3> minvT = invertMatrix<3>(mTBe);
    const double rLr = 1.0 / minvT(2, 2);

    constexpr double c015 = 0.15e-6;
    constexpr double c001 = 0.01e-6;
    constexpr double gSrc = 1.0 / 8000.0;
    constexpr double gRet = 1.0 / 55000.0;
    constexpr double gOutGnd = 1.0 / 25000.0 + 1.0 / 6000.0;
    const double gSw = bypassSw ? 1.0e3 : 1.0e-8;
    const double gC15 = c015 / dt;
    const double gC01 = c001 / dt;

    Mat<4, 4> mH{};
    mH(0, 0) = gSrc + gC15; mH(0, 1) = -gC15;
    mH(1, 0) = -gC15;      mH(1, 1) = gC15 + gSw; mH(1, 2) = -gSw;
    mH(2, 1) = -gSw;        mH(2, 2) = gSw + gRet; mH(2, 3) = -gRet;
    mH(3, 2) = -gRet;       mH(3, 3) = gRet + gOutGnd + gC01;
    const Mat<4, 4> minvH = invertMatrix<4>(mH);
    const double rTb = minvH(1, 1) + minvH(2, 2) - 2.0 * minvH(1, 2);
    const Vec<4> kVec = {
        minvH(0, 1) - minvH(0, 2),
        minvH(1, 1) - minvH(1, 2),
        minvH(2, 1) - minvH(2, 2),
        minvH(3, 1) - minvH(3, 2),
    };

    const Vec<3> xTPrev = {xT0, xT1, xT2};
    Vec<3> rhsT{};
    for (std::size_t r = 0; r < 3; ++r) {
        rhsT[r] = cTDt(r, 0) * xTPrev[0] + cTDt(r, 1) * xTPrev[1] + cTDt(r, 2) * xTPrev[2];
    }
    rhsT[0] += uLfo / 15000.0;
    Vec<3> xT0Vec{};
    for (std::size_t r = 0; r < 3; ++r) {
        xT0Vec[r] = minvT(r, 0) * rhsT[0] + minvT(r, 1) * rhsT[1] + minvT(r, 2) * rhsT[2];
    }
    const double vLrOc = xT0Vec[2] * rLr;

    const Vec<4> rhsA = {gSrc * uPre + gC15 * vC15Prev, -gC15 * vC15Prev, 0.0, gC01 * vOutPrev};
    Vec<4> xAOc{};
    for (std::size_t r = 0; r < 4; ++r) {
        xAOc[r] = minvH(r, 0) * rhsA[0] + minvH(r, 1) * rhsA[1] + minvH(r, 2) * rhsA[2] + minvH(r, 3) * rhsA[3];
    }
    const double vTbOc = xAOc[1] - xAOc[2];

    double iTb = 0.0;
    if (bypassSw) {
        vTb = vTbOc;
        double lo = -3.0, hi = 3.0;
        for (int it = 0; it < 36; ++it) {
            const double mid = 0.5 * (lo + hi);
            const double f = mid - vLrOc + 2.0 * rLr * evalDiode(0.5 * mid, 0.0, kDoa91Nominal).current;
            if (f < 0.0) lo = mid; else hi = mid;
        }
        vLr = 0.5 * (lo + hi);
    } else {
        for (int it = 0; it < 15; ++it) {
            const auto dP = evalDiode(0.5 * (vLr + vTb), 0.0, kDoa91Nominal);
            const auto dM = evalDiode(0.5 * (vLr - vTb), 0.0, kDoa91Nominal);
            const double f1 = vTb - vTbOc + rTb * (dP.current - dM.current);
            const double f2 = vLr - vLrOc + rLr * (dP.current + dM.current);
            if (std::abs(f1) < 1.0e-10 && std::abs(f2) < 1.0e-10) {
                break;
            }
            const double gp = 0.5 * dP.dIdv;
            const double gm = 0.5 * dM.dIdv;
            const double j00 = 1.0 + rTb * (gp + gm);
            const double j01 = rTb * (gp - gm);
            const double j10 = rLr * (gp - gm);
            const double j11 = 1.0 + rLr * (gp + gm);
            const double det = j00 * j11 - j01 * j10;
            const double dVtb = (-f1 * j11 + f2 * j01) / det;
            const double dVlr = (-j00 * f2 + j10 * f1) / det;
            const double sc = std::min(1.0, 0.05 / std::max({1.0e-12, std::abs(dVtb), std::abs(dVlr)}));
            vTb += sc * dVtb;
            vLr += sc * dVlr;
        }
        iTb = evalDiode(0.5 * (vLr + vTb), 0.0, kDoa91Nominal).current
            - evalDiode(0.5 * (vLr - vTb), 0.0, kDoa91Nominal).current;
    }

    xT0 = xT0Vec[0] - minvT(0, 2) * vLr;
    xT1 = xT0Vec[1] - minvT(1, 2) * vLr;
    xT2 = xT0Vec[2] - minvT(2, 2) * vLr;
    const Vec<4> xA = {
        xAOc[0] - kVec[0] * iTb,
        xAOc[1] - kVec[1] * iTb,
        xAOc[2] - kVec[2] * iTb,
        xAOc[3] - kVec[3] * iTb,
    };
    vC15Prev = xA[0] - xA[1];
    vOutPrev = xA[3];
    outV = vOutPrev;
}

} // namespace et5m::dsp
