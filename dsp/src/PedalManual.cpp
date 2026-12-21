#include "et5m/PedalManual.hpp"

#include <algorithm>
#include <cmath>

namespace et5m::dsp {

namespace {

constexpr int kIdxPci = 5, kIdxPbi = 4, kIdxPei = 8;
constexpr int kIdxPsPed = 0, kIdxPCol = 1, kIdxPedOut = 15;
constexpr double kR_Qmix = (100000.0 * 500000.0) / 600000.0; // 83333.33 ohm
constexpr double kGth = 1.0 / 35000.0 + 1.0 / 5000.0 + 1.0 / kR_Qmix;
constexpr double kRth = 1.0 / kGth; // 4156.78 ohm

} // namespace

void PedalManual::rebuildPostKeyerMatrix() noexcept {
    const double dt = 1.0 / sampleRate_;
    const auto& p = kQgePnpNominal;

    gPk_.fill(0.0);
    Mat<kPkNodes, kPkNodes> cPk{};

    auto addG = [&](int a, int b, double g) noexcept {
        if (a >= 0) gPk_(static_cast<std::size_t>(a), static_cast<std::size_t>(a)) += g;
        if (b >= 0) gPk_(static_cast<std::size_t>(b), static_cast<std::size_t>(b)) += g;
        if (a >= 0 && b >= 0) {
            gPk_(static_cast<std::size_t>(a), static_cast<std::size_t>(b)) -= g;
            gPk_(static_cast<std::size_t>(b), static_cast<std::size_t>(a)) -= g;
        }
    };
    auto addR = [&](int a, int b, double r) noexcept { addG(a, b, 1.0 / r); };
    auto addC = [&](int a, int b, double cVal) noexcept {
        if (a >= 0) cPk(static_cast<std::size_t>(a), static_cast<std::size_t>(a)) += cVal;
        if (b >= 0) cPk(static_cast<std::size_t>(b), static_cast<std::size_t>(b)) += cVal;
        if (a >= 0 && b >= 0) {
            cPk(static_cast<std::size_t>(a), static_cast<std::size_t>(b)) -= cVal;
            cPk(static_cast<std::size_t>(b), static_cast<std::size_t>(a)) -= cVal;
        }
    };

    // Nodes: 0:ps_ped, 1:p_col, 2:p_in2, 3:pb, 4:pbi, 5:pci, 6:pc, 7:pe, 8:pei,
    //        9:pout1, 10:pflt, 11:brd1, 12:trb1, 13:pvol_top, 14:pvol_w, 15:ped_out
    constexpr int psPed = 0, pCol = 1, pIn2 = 2, pb = 3, pbi = 4, pci = 5, pc = 6, pe = 7, pei = 8;
    constexpr int pout1 = 9, pflt = 10, brd1 = 11, trb1 = 12, pvolTop = 13, pvolW = 14, pedOut = 15;

    addR(psPed, -1, 1.0e-3);
    addR(psPed, pCol, 3000.0);
    addC(pCol, -1, 0.2e-6);
    addR(pCol, pIn2, 10.0e3);
    addC(pIn2, pb, 0.2e-6);
    addR(pb, psPed, 80.0e3);
    addR(pb, -1, 10.0e3);
    addR(pe, pei, p.re);
    addR(pb, pbi, p.rb);
    addR(pc, pci, p.rc);
    addC(pb, pc, 0.04e-6); // Active Miller integrator
    addR(pe, -1, 1000.0);
    addC(pe, -1, 30.0e-6);
    addR(pc, psPed, 10.0e3);
    addC(pc, pout1, 10.0e-6);
    addR(pout1, pflt, 10.0e3);
    addC(pflt, -1, 0.1e-6);

    addR(pflt, brd1, 80.0e3);
    addC(brd1, -1, 0.1e-6);
    addR(brd1, -1, 150.0e3);
    addR(brd1, pvolTop, (appliedStopMask_ & kBourdonBit) ? 1.0e-3 : 100.0e6);

    addR(pflt, trb1, 150.0e3);
    addC(trb1, -1, 0.01e-6);
    addR(trb1, -1, 150.0e3);
    addR(trb1, pvolTop, (appliedStopMask_ & kTromboneBit) ? 1.0e-3 : 100.0e6);

    addR(pvolTop, pvolW, std::max(1.0, 50000.0 * (1.0 - appliedVol_)));
    addR(pvolW, -1, std::max(1.0, 50000.0 * appliedVol_) + 5000.0);
    addR(pvolW, pedOut, 100.0e3);
    addR(pedOut, -1, rOutLoadOhms_);

    for (std::size_t i = 0; i < kPkNodes; ++i) {
        gPk_(i, i) += 1.0e-12;
    }

    Mat<kPkNodes, kPkNodes> mBe{};
    for (std::size_t i = 0; i < kPkNodes * kPkNodes; ++i) {
        cPkDt_.data[i] = cPk.data[i] / dt;
        mBe.data[i] = cPkDt_.data[i] + gPk_.data[i];
    }
    mPkInv_ = invertMatrix<kPkNodes>(mBe);

    const std::array<int, 3> idx3 = {kIdxPci, kIdxPbi, kIdxPei};
    for (std::size_t r = 0; r < 3; ++r) {
        for (std::size_t c = 0; c < 3; ++c) {
            z3_(r, c) = mPkInv_(static_cast<std::size_t>(idx3[r]), static_cast<std::size_t>(idx3[c]));
        }
    }

    numCpkDtNz_ = 0;
    std::array<bool, kPkNodes> rowAct{};
    rowAct[kIdxPsPed] = true;
    rowAct[kIdxPCol] = true;
    for (std::size_t r = 0; r < kPkNodes; ++r) {
        for (std::size_t c = 0; c < kPkNodes; ++c) {
            const double val = cPkDt_(r, c);
            if (std::abs(val) > 1.0e-30 && numCpkDtNz_ < cPkDtNz_.size()) {
                cPkDtNz_[numCpkDtNz_++] = SparseEntry{static_cast<uint8_t>(r), static_cast<uint8_t>(c), val};
                rowAct[r] = true;
            }
        }
    }
    numActivePkRhs_ = 0;
    for (std::size_t r = 0; r < kPkNodes; ++r) {
        if (rowAct[r]) {
            activePkRhsRows_[numActivePkRhs_++] = static_cast<uint8_t>(r);
        }
    }
}

void PedalManual::solveQped3Port(const Vec<3>& xOc3, Vec<3>& x3, Vec<3>& outI3) const noexcept {
    const auto& p = kQgePnpNominal;
    for (int it = 0; it < 20; ++it) {
        const double veb = x3[2] - x3[1];
        const double vcb = x3[0] - x3[1];
        const auto gp = evalGpPnp(veb, vcb, p);
        const Vec<3> iVec = {-gp.ic, -gp.ib, gp.ie};

        Vec<3> res{};
        double maxRes = 0.0;
        for (std::size_t r = 0; r < 3; ++r) {
            const double zi = z3_(r, 0) * iVec[0] + z3_(r, 1) * iVec[1] + z3_(r, 2) * iVec[2];
            res[r] = x3[r] + zi - xOc3[r];
            maxRes = std::max(maxRes, std::abs(res[r]));
        }
        if (maxRes < 1.0e-8) {
            outI3 = iVec;
            return;
        }

        // Exact analytical 3x3 Jacobian: I_3 + Z3 * d(iVec)/dx3
        const double dieDveb = gp.dicDveb + gp.dibDveb;
        const double dieDvcb = gp.dicDvcb + gp.dibDvcb;
        Mat<3, 3> dIdx{};
        dIdx(0, 0) = -gp.dicDvcb;
        dIdx(0, 1) = gp.dicDveb + gp.dicDvcb;
        dIdx(0, 2) = -gp.dicDveb;
        dIdx(1, 0) = -gp.dibDvcb;
        dIdx(1, 1) = gp.dibDveb + gp.dibDvcb;
        dIdx(1, 2) = -gp.dibDveb;
        dIdx(2, 0) = dieDvcb;
        dIdx(2, 1) = -(dieDveb + dieDvcb);
        dIdx(2, 2) = dieDveb;

        Mat<3, 3> jMat = Mat<3, 3>::identity();
        for (std::size_t r = 0; r < 3; ++r) {
            for (std::size_t c = 0; c < 3; ++c) {
                jMat(r, c) += z3_(r, 0) * dIdx(0, c) + z3_(r, 1) * dIdx(1, c) + z3_(r, 2) * dIdx(2, c);
            }
        }
        const Vec<3> dx = solveLinear<3>(jMat, {-res[0], -res[1], -res[2]});
        const double dVeb = dx[2] - dx[1];
        const double dVcb = dx[0] - dx[1];
        const double sc = std::min(1.0, 0.03 / std::max({1.0e-12, std::abs(dVeb), std::abs(dVcb)}));
        x3[0] += sc * dx[0];
        x3[1] += sc * dx[1];
        x3[2] += sc * dx[2];
    }
    const auto gp = evalGpPnp(x3[2] - x3[1], x3[0] - x3[1], p);
    outI3 = {-gp.ic, -gp.ib, gp.ie};
}

void PedalManual::solvePostKeyerDcInit() noexcept {
    const Mat<kPkNodes, kPkNodes> gInv = invertMatrix<kPkNodes>(gPk_);
    const std::array<int, 3> idx3 = {kIdxPci, kIdxPbi, kIdxPei};
    Mat<3, 3> zDc{};
    for (std::size_t r = 0; r < 3; ++r) {
        for (std::size_t c = 0; c < 3; ++c) {
            zDc(r, c) = gInv(static_cast<std::size_t>(idx3[r]), static_cast<std::size_t>(idx3[c]));
        }
    }

    const double bPs = psPed_ / 1.0e-3;
    Vec<kPkNodes> xOc0{};
    for (std::size_t r = 0; r < kPkNodes; ++r) {
        xOc0[r] = gInv(r, kIdxPsPed) * bPs;
    }

    const Vec<3> xOc3 = {xOc0[kIdxPci], xOc0[kIdxPbi], xOc0[kIdxPei]};
    Vec<3> x3 = {-1.8, -1.1, -0.95};

    // Solve DC 3-port against zDc (temporarily using same analytical Newton)
    const auto& p = kQgePnpNominal;
    Vec<3> i3{};
    for (int it = 0; it < 40; ++it) {
        const double veb = x3[2] - x3[1];
        const double vcb = x3[0] - x3[1];
        const auto gp = evalGpPnp(veb, vcb, p);
        i3 = {-gp.ic, -gp.ib, gp.ie};
        Vec<3> res{};
        double maxRes = 0.0;
        for (std::size_t r = 0; r < 3; ++r) {
            res[r] = x3[r] + zDc(r, 0) * i3[0] + zDc(r, 1) * i3[1] + zDc(r, 2) * i3[2] - xOc3[r];
            maxRes = std::max(maxRes, std::abs(res[r]));
        }
        if (maxRes < 1.0e-11) break;
        const double dieDveb = gp.dicDveb + gp.dibDveb;
        const double dieDvcb = gp.dicDvcb + gp.dibDvcb;
        Mat<3, 3> dIdx{};
        dIdx(0, 0) = -gp.dicDvcb; dIdx(0, 1) = gp.dicDveb + gp.dicDvcb; dIdx(0, 2) = -gp.dicDveb;
        dIdx(1, 0) = -gp.dibDvcb; dIdx(1, 1) = gp.dibDveb + gp.dibDvcb; dIdx(1, 2) = -gp.dibDveb;
        dIdx(2, 0) = dieDvcb;     dIdx(2, 1) = -(dieDveb + dieDvcb);   dIdx(2, 2) = dieDveb;
        Mat<3, 3> jMat = Mat<3, 3>::identity();
        for (std::size_t r = 0; r < 3; ++r) {
            for (std::size_t c = 0; c < 3; ++c) {
                jMat(r, c) += zDc(r, 0) * dIdx(0, c) + zDc(r, 1) * dIdx(1, c) + zDc(r, 2) * dIdx(2, c);
            }
        }
        const Vec<3> dx = solveLinear<3>(jMat, {-res[0], -res[1], -res[2]});
        const double sc = std::min(1.0, 0.03 / std::max({1.0e-12, std::abs(dx[2] - dx[1]), std::abs(dx[0] - dx[1])}));
        x3[0] += sc * dx[0]; x3[1] += sc * dx[1]; x3[2] += sc * dx[2];
    }

    for (std::size_t r = 0; r < kPkNodes; ++r) {
        double acc = xOc0[r];
        for (std::size_t c = 0; c < 3; ++c) {
            acc -= gInv(r, static_cast<std::size_t>(idx3[c])) * i3[c];
        }
        xPk_[r] = acc;
    }
}

void PedalManual::prepare(double sampleRatePedal,
                          double rOutLoadOhms,
                          bool suppressCommonModeThump) noexcept {
    sampleRate_ = std::max(12000.0, sampleRatePedal);
    rOutLoadOhms_ = std::max(1000.0, rOutLoadOhms);
    suppressCommonModeThump_ = suppressCommonModeThump;
    appliedStopMask_ = stopMask_;
    appliedVol_ = vol_;
    rebuildPostKeyerMatrix();
    reset();
}

void PedalManual::reset() noexcept {
    keyDown_.fill(false);
    vcap_.fill(0.0);
    vc3u_.fill(0.0);
    qksVeb_.fill(-0.8);
    qksVcb_.fill(-9.0);

    const double rVrTop = std::max(1.0, 3000.0 * (1.0 - wVr_));
    const double rVrBot = std::max(1.0, 3000.0 * wVr_);
    const double rEbUp = 15000.0 + rVrTop;
    double vps = -11.0;
    for (int it = 0; it < 12; ++it) {
        const double vebBus = vps * rVrBot / (rEbUp + rVrBot);
        const double iPed = std::abs(vps) * 0.000095;
        vps = -12.0 + 500.0 * (iPed + std::abs(vps - vebBus) / rEbUp);
    }
    psPed_ = vps;
    veBus_ = vps * rVrBot / (rEbUp + rVrBot);
    ke_ = veBus_;

    solvePostKeyerDcInit();
}

void PedalManual::setStops(bool bourdon, bool trombone) noexcept {
    uint8_t m = 0;
    if (bourdon) m |= kBourdonBit;
    if (trombone) m |= kTromboneBit;
    setStopMask(m);
}

void PedalManual::setStopMask(uint8_t mask) noexcept {
    stopMask_ = mask & 0x03u;
}

void PedalManual::setSustain(bool sustainOn, double wVr) noexcept {
    sustainOn_ = sustainOn;
    wVr_ = std::clamp(wVr, 0.05, 0.95);
}

void PedalManual::setVolume(double vol01) noexcept {
    vol_ = std::clamp(vol01, 0.01, 0.99);
}

void PedalManual::setKeyState(int midiNote, bool isDown) noexcept {
    if (midiNote < kFirstMidi || midiNote >= kFirstMidi + kNumKeys) {
        return;
    }
    keyDown_[static_cast<std::size_t>(midiNote - kFirstMidi)] = isDown;
}

void PedalManual::releaseAllKeys() noexcept {
    keyDown_.fill(false);
}

void PedalManual::solveQksAtVth(double vTh,
                                double pColVal,
                                double& veb,
                                double& vcb,
                                double& outVbExt,
                                double& outIc,
                                double& outIe) const noexcept {
    const auto& p = kQgePnpNominal;

    // Warm-start from previous sample (or clamp near cutoff if far away)
    veb = std::clamp(veb, -1.5, 0.40);
    if (std::abs(vcb - (pColVal - (ke_ - veb))) > 2.0) {
        veb = std::clamp(ke_ - vTh, -1.2, 0.35);
        vcb = pColVal - (ke_ - veb);
    }

    for (int it = 0; it < 20; ++it) {
        const auto gp = evalGpPnp(veb, vcb, p);
        const double f1 = veb + gp.ie * p.re + (kRth + p.rb) * gp.ib - (ke_ - vTh);
        const double f2 = vcb - (pColVal + gp.ic * p.rc - (ke_ - gp.ie * p.re - veb));
        if (std::abs(f1) < 1.0e-8 && std::abs(f2) < 1.0e-8) {
            break;
        }
        const double dieDveb = gp.dicDveb + gp.dibDveb;
        const double dieDvcb = gp.dicDvcb + gp.dibDvcb;
        const double j00 = 1.0 + dieDveb * p.re + (kRth + p.rb) * gp.dibDveb;
        const double j01 = dieDvcb * p.re + (kRth + p.rb) * gp.dibDvcb;
        const double j10 = -1.0 - gp.dicDveb * p.rc - dieDveb * p.re;
        const double j11 = 1.0 - gp.dicDvcb * p.rc - dieDvcb * p.re;
        const double det = j00 * j11 - j01 * j10;
        if (std::abs(det) < 1.0e-30) {
            break;
        }
        const double dVeb = (-f1 * j11 + f2 * j01) / det;
        const double dVcb = (-j00 * f2 + j10 * f1) / det;
        const double sc = std::min({
            1.0,
            0.03 / std::max(1.0e-12, std::abs(dVeb)),
            0.50 / std::max(1.0e-12, std::abs(dVcb)),
        });
        veb += sc * dVeb;
        vcb += sc * dVcb;
    }

    const auto gp = evalGpPnp(veb, vcb, p);
    const double vbI = ke_ - gp.ie * p.re - veb;
    outVbExt = vbI - gp.ib * p.rb;
    outIc = gp.ic;
    outIe = gp.ie;
}

void PedalManual::solveQksChannel(int ch,
                                  double vqMixTh,
                                  double pColVal,
                                  double& outVbExt,
                                  double& outIc,
                                  double& outIe) noexcept {
    const auto chu = static_cast<std::size_t>(ch);
    const double vTh = kRth * (vcap_[chu] / 35000.0 + (vqMixTh - vc3u_[chu]) / kR_Qmix);
    solveQksAtVth(vTh, pColVal, qksVeb_[chu], qksVcb_[chu], outVbExt, outIc, outIe);
}

double PedalManual::stepCoupledPedal(const std::array<double, kNumKeys>& uTh) noexcept {
    if (stopMask_ != appliedStopMask_ || std::abs(vol_ - appliedVol_) > 5.0e-4) {
        appliedStopMask_ = stopMask_;
        appliedVol_ = vol_;
        rebuildPostKeyerMatrix();
    }

    const double dt = 1.0 / sampleRate_;
    constexpr double kC3 = 3.0e-6;
    constexpr double kC10 = 10.0e-6;
    constexpr double kC200 = 200.0e-6;

    const double rVrTop = std::max(1.0, 3000.0 * (1.0 - wVr_));
    const double rVrBot = std::max(1.0, 3000.0 * wVr_);
    const double rEbUp = 15000.0 + rVrTop;

    // Active keys (or keys still holding/decaying sustain charge)
    std::array<int, kNumKeys> activeList{};
    int nActive = 0;
    for (int k = 0; k < kNumKeys; ++k) {
        const auto ku = static_cast<std::size_t>(k);
        if (keyDown_[ku] || vcap_[ku] < -1.0e-4 || std::abs(vc3u_[ku]) > 1.0e-5) {
            activeList[static_cast<std::size_t>(nActive++)] = k;
        }
    }
    const int nIdle = kNumKeys - nActive;
    const double iColIdle = -0.40e-6 * static_cast<double>(nIdle);

    // 1. Key-bus & Sustain-bus equilibrium (OA91 KCL)
    double gKb = 1.0 / 2000.0;
    double rhsKb = psPed_ / 2000.0;
    constexpr double gKeySw = 1.0 / 5.0; // 5 ohm contact resistance (unconditionally stable at 48 kHz)
    for (int idx = 0; idx < nActive; ++idx) {
        const int k = activeList[static_cast<std::size_t>(idx)];
        const auto ku = static_cast<std::size_t>(k);
        if (keyDown_[ku]) {
            gKb += gKeySw;
            rhsKb += gKeySw * vcap_[ku];
        }
    }
    const double vKeyBus = rhsKb / gKb;

    const double vThSus = sustainOn_ ? psPed_ : 0.0;
    const double rThSus = sustainOn_ ? 3000.0 : 9000.0;
    double minVc = 0.0;
    for (int idx = 0; idx < nActive; ++idx) {
        minVc = std::min(minVc, vcap_[static_cast<std::size_t>(activeList[static_cast<std::size_t>(idx)])]);
    }
    double vSus = vThSus;
    if (vThSus > minVc && nActive > 0) {
        // Safeguarded 1D Newton-Raphson (monotone increasing f(v) = v - vTh + R * sum I_D(v - vc_k))
        double lo = std::min(minVc, vThSus) - 0.1;
        double hi = std::max(vThSus, 0.1) + 0.1;
        vSus = std::clamp(0.5 * (lo + hi), lo, hi);
        for (int it = 0; it < 12; ++it) {
            double iSum = 0.0;
            double gSum = 0.0;
            for (int idx = 0; idx < nActive; ++idx) {
                const int k = activeList[static_cast<std::size_t>(idx)];
                const auto d = evalDiode(vSus - vcap_[static_cast<std::size_t>(k)], 0.0, kDoa91Nominal);
                iSum += d.current;
                gSum += d.dIdv;
            }
            const double f = vSus - (vThSus - rThSus * iSum);
            if (std::abs(f) < 1.0e-6) {
                break;
            }
            if (f < 0.0) lo = vSus; else hi = vSus;
            const double df = 1.0 + rThSus * gSum;
            double vNext = vSus - f / df;
            if (!(vNext > lo && vNext < hi)) {
                vNext = 0.5 * (lo + hi);
            }
            vSus = vNext;
        }
    }

    // 2. Solve Q_ks active channels self-consistently with p_col collector node
    double pColVal = xPk_[kIdxPCol];
    std::array<double, kNumKeys> vbArr{};
    double icSum = iColIdle;
    double ieSum = 0.0;
    double icAcSum = 0.0;
    for (int iter = 0; iter < 2; ++iter) {
        icSum = iColIdle;
        ieSum = 0.0;
        icAcSum = 0.0;
        for (int idx = 0; idx < nActive; ++idx) {
            const int k = activeList[static_cast<std::size_t>(idx)];
            const auto ku = static_cast<std::size_t>(k);
            double vbExt = 0.0, icK = 0.0, ieK = 0.0;
            solveQksChannel(k, uTh[ku], pColVal, vbExt, icK, ieK);
            vbArr[ku] = vbExt;
            icSum += icK;
            ieSum += ieK;
            if (suppressCommonModeThump_) {
                const double vThDc = kRth * (vcap_[ku] / 35000.0 + (0.0 - vc3u_[ku]) / kR_Qmix);
                double vebDc = qksVeb_[ku];
                double vcbDc = qksVcb_[ku];
                double vbDc = 0.0, icDc = 0.0, ieDc = 0.0;
                solveQksAtVth(vThDc, pColVal, vebDc, vcbDc, vbDc, icDc, ieDc);
                icAcSum += (icK - icDc);
            }
        }
        const double pColNew = psPed_ + 3000.0 * (suppressCommonModeThump_ ? icAcSum : icSum);
        const bool converged = (std::abs(pColNew - pColVal) < 1.0e-4);
        pColVal = pColNew;
        if (converged) {
            break;
        }
    }

    // 3. Semi-implicit ODE step for vcap, vc3u, psPed, veBus, ke
    for (int idx = 0; idx < nActive; ++idx) {
        const int k = activeList[static_cast<std::size_t>(idx)];
        const auto ku = static_cast<std::size_t>(k);
        const double iD = evalDiode(vSus - vcap_[ku], 0.0, kDoa91Nominal).current;
        const double iBias = (vbArr[ku] - vcap_[ku]) / 35000.0;
        if (keyDown_[ku]) {
            // Backward Euler on stiff key switch conductance
            const double num = vcap_[ku] + (dt / kC10) * (iD + iBias + gKeySw * vKeyBus);
            const double den = 1.0 + (dt / kC10) * gKeySw;
            vcap_[ku] = std::clamp(num / den, -12.0, 0.0);
        } else {
            vcap_[ku] = std::clamp(vcap_[ku] + (dt / kC10) * (iD + iBias), -12.0, 0.0);
            if (vcap_[ku] > -1.0e-5) {
                vcap_[ku] = 0.0;
            }
        }
        vc3u_[ku] += (dt / (kR_Qmix * kC3)) * (uTh[ku] - vc3u_[ku] - vbArr[ku]);
    }

    const double iEmRes = (veBus_ - ke_) / 1000.0;
    const double iPedDc = 1.059e-3 * (std::abs(psPed_) / 11.157);
    const double iSusPs = sustainOn_ ? ((vSus - psPed_) / 3000.0) : 0.0;
    const double dPs = ((-12.0 - psPed_) / 500.0 + (veBus_ - psPed_) / rEbUp +
                        (vKeyBus - psPed_) / 2000.0 + (pColVal - psPed_) / 3000.0 + iSusPs + iPedDc) / kC200;
    const double dEb = ((psPed_ - veBus_) / rEbUp - veBus_ / rVrBot - ieSum) / kC200;
    const double dKe = dEb + (iEmRes - ieSum) / kC10;

    psPed_ += dt * dPs;
    veBus_ += dt * dEb;
    ke_ += dt * dKe;

    // 4. Post-keyer 16-node Backward-Euler MNA + 3-port nonlinear Q_ped
    Vec<kPkNodes> rhs{};
    for (std::size_t k = 0; k < numCpkDtNz_; ++k) {
        const auto& e = cPkDtNz_[k];
        rhs[e.row] += e.val * xPk_[e.col];
    }
    rhs[kIdxPsPed] += psPed_ / 1.0e-3;
    const double icPostKeyer = suppressCommonModeThump_ ? icAcSum : icSum;
    rhs[kIdxPCol] += icPostKeyer;

    Vec<kPkNodes> xOc{};
    for (std::size_t idx = 0; idx < numActivePkRhs_; ++idx) {
        const std::size_t c = activePkRhsRows_[idx];
        const double rVal = rhs[c];
        for (std::size_t r = 0; r < kPkNodes; ++r) {
            xOc[r] += mPkInv_(r, c) * rVal;
        }
    }

    const Vec<3> xOc3 = {xOc[kIdxPci], xOc[kIdxPbi], xOc[kIdxPei]};
    Vec<3> x3 = {xPk_[kIdxPci], xPk_[kIdxPbi], xPk_[kIdxPei]};
    Vec<3> i3{};
    solveQped3Port(xOc3, x3, i3);

    const std::array<int, 3> idx3 = {kIdxPci, kIdxPbi, kIdxPei};
    for (std::size_t r = 0; r < kPkNodes; ++r) {
        double acc = xOc[r];
        for (std::size_t c = 0; c < 3; ++c) {
            acc -= mPkInv_(r, static_cast<std::size_t>(idx3[c])) * i3[c];
        }
        xPk_[r] = acc;
    }
    return xPk_[kIdxPedOut];
}

double PedalManual::processSample(const ToneGenerator& tg) noexcept {
    std::array<double, kNumKeys> uTh{};
    for (int k = 0; k < kNumKeys; ++k) {
        const auto ku = static_cast<std::size_t>(k);
        if (keyDown_[ku] || vcap_[ku] < -1.0e-4) {
            const double vFund = tg.samplePitch(kFirstMidi + k);
            const double vQuint = tg.samplePitch(kFirstMidi + k + 7);
            uTh[ku] = (5.0 / 6.0) * vFund + (1.0 / 6.0) * vQuint;
        }
    }
    return stepCoupledPedal(uTh);
}

double PedalManual::processTestDrive(double fundVolts, double quintVolts, bool key0Down) noexcept {
    keyDown_.fill(false);
    keyDown_[0] = key0Down;
    std::array<double, kNumKeys> uTh{};
    uTh[0] = (5.0 / 6.0) * fundVolts + (1.0 / 6.0) * quintVolts;
    return stepCoupledPedal(uTh);
}

double PedalManual::getKeyVcap(int keyIdx) const noexcept {
    if (keyIdx < 0 || keyIdx >= kNumKeys) {
        return 0.0;
    }
    return vcap_[static_cast<std::size_t>(keyIdx)];
}

} // namespace et5m::dsp
