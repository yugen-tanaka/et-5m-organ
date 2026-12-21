#include "et5m/TubeMainAmp.hpp"

#include <algorithm>
#include <cmath>

namespace et5m::dsp {

namespace {

// Node indices [0..25] matching the Stage 5 main amp SPICE reference
constexpr int kBRaw = 0, kBPre = 1, kBS2 = 2, kBDec = 3, kInNode = 4, kGS1 = 5, kKS1 = 6, kPS1 = 7;
constexpr int kExpIn = 8, kNCdsTop = 9, kKS2 = 10, kKNfb = 11, kPS2 = 12, kGPi = 13, kKPi = 14, kKPiTap = 15;
constexpr int kPPi = 16, kGOut1 = 17, kGOut2 = 18, kKOut = 19, kPOut1 = 20, kPOut2 = 21, kSpkOut = 22;
constexpr int kIlP1 = 23, kIlP2 = 24, kIlS = 25;

// 9 nonlinear branches (positive = current leaving first node, entering second node)
constexpr std::array<int, 9> kBrPos = {kPS1, kPS2, kPPi, kPOut1, kBPre, kPOut2, kBPre, kGOut1, kGOut2};
constexpr std::array<int, 9> kBrNeg = {kKS1, kKS2, kKPi, kKOut,  kKOut, kKOut,  kKOut, kKOut,  kKOut};

// 11 unique port voltages:
// 0:vpk1, 1:vgk1, 2:vpk2, 3:vgk2, 4:vpk_pi, 5:vgk_pi,
// 6:vpk_o1, 7:vg2k, 8:vgk_o1, 9:vpk_o2, 10:vgk_o2
constexpr std::array<int, 11> kPtPos = {kPS1, kGS1, kPS2, kNCdsTop, kPPi, kGPi, kPOut1, kBPre, kGOut1, kPOut2, kGOut2};
constexpr std::array<int, 11> kPtNeg = {kKS1, kKS1, kKS2, kKS2,     kKPi, kKPi, kKOut,  kKOut, kKOut,  kKOut,  kKOut};

} // namespace

void TubeMainAmp::buildMatrices() noexcept {
    const double dt = 1.0 / sampleRateOs_;
    gMat_.fill(0.0);
    Mat<kNumVars, kNumVars> cMat{};

    auto addG = [&](int a, int b, double g) noexcept {
        if (a >= 0) gMat_(static_cast<std::size_t>(a), static_cast<std::size_t>(a)) += g;
        if (b >= 0) gMat_(static_cast<std::size_t>(b), static_cast<std::size_t>(b)) += g;
        if (a >= 0 && b >= 0) {
            gMat_(static_cast<std::size_t>(a), static_cast<std::size_t>(b)) -= g;
            gMat_(static_cast<std::size_t>(b), static_cast<std::size_t>(a)) -= g;
        }
    };
    auto addR = [&](int a, int b, double r) noexcept { addG(a, b, 1.0 / r); };
    auto addC = [&](int a, int b, double cVal) noexcept {
        if (a >= 0) cMat(static_cast<std::size_t>(a), static_cast<std::size_t>(a)) += cVal;
        if (b >= 0) cMat(static_cast<std::size_t>(b), static_cast<std::size_t>(b)) += cVal;
        if (a >= 0 && b >= 0) {
            cMat(static_cast<std::size_t>(a), static_cast<std::size_t>(b)) -= cVal;
            cMat(static_cast<std::size_t>(b), static_cast<std::size_t>(a)) -= cVal;
        }
    };
    auto addTubeCaps = [&](int np, int ng, int nk, double ccg, double cgp, double ccp) noexcept {
        addC(ng, nk, ccg);
        addC(ng, np, cgp);
        addC(np, nk, ccp);
    };

    // Power supply & decoupling
    addR(kBRaw, -1, 1.0e-3);
    addC(kBRaw, -1, 40.0e-6);
    addR(kBRaw, kBPre, 5.0e3);
    addC(kBPre, -1, 40.0e-6);
    addR(kBPre, kBS2, 20.0e3);
    addC(kBS2, -1, 10.0e-6);

    // Input & 12AX7 Stage 1
    addR(kInNode, -1, 1.0e3);
    addC(kInNode, kGS1, 0.01e-6);
    addR(kGS1, -1, 500.0e3);
    addR(kKS1, -1, 1.0e3);
    addR(kBS2, kBDec, 30.0e3);
    addC(kBDec, -1, 10.0e-6);
    addR(kBDec, kPS1, 250.0e3);
    addTubeCaps(kPS1, kGS1, kKS1, kTube12AX7.ccg, kTube12AX7.cgp, kTube12AX7.ccp);
    addR(kPS1, kKS1, 1.0e8);
    addC(kPS1, kExpIn, 0.05e-6);
    addR(kExpIn, -1, 250.0e3);

    // CdS Expression & 12AX7 Stage 2 + NFB tail
    addG(kExpIn, kNCdsTop, gCdsApplied_);
    addR(kNCdsTop, -1, 250.0e3);
    addR(kNCdsTop, -1, 500.0e3);
    addR(kKS2, kKNfb, 1.0e3);
    addC(kKS2, kKNfb, 10.0e-6);
    addR(kKNfb, -1, 100.0);
    addR(kBS2, kPS2, 100.0e3);
    addTubeCaps(kPS2, kNCdsTop, kKS2, kTube12AX7.ccg, kTube12AX7.cgp, kTube12AX7.ccp);
    addR(kPS2, kKS2, 1.0e8);
    addC(kPS2, kGPi, 0.05e-6);

    // 6AV6 Cathodyne PI
    addR(kGPi, kKPiTap, 1.0e6);
    addR(kKPi, kKPiTap, 1.0e3);
    addR(kKPiTap, -1, 50.0e3);
    addR(kBPre, kPPi, 50.0e3);
    addTubeCaps(kPPi, kGPi, kKPi, kTube6AV6.ccg, kTube6AV6.cgp, kTube6AV6.ccp);
    addR(kPPi, kKPi, 1.0e8);
    addC(kPPi, kGOut1, 0.05e-6);
    addC(kKPiTap, kGOut2, 0.05e-6);
    addR(kGOut1, -1, 250.0e3);
    addR(kGOut2, -1, 250.0e3);

    // Dual 7189 PP
    addR(kKOut, -1, 130.0);
    addC(kKOut, -1, 10.0e-6);
    addTubeCaps(kPOut1, kGOut1, kKOut, kTube7189.ccg, kTube7189.cgp, kTube7189.ccp);
    addTubeCaps(kPOut2, kGOut2, kKOut, kTube7189.ccg, kTube7189.cgp, kTube7189.ccp);
    addR(kPOut1, kKOut, 1.0e8);
    addR(kPOut2, kKOut, 1.0e8);
    addR(kBPre, kKOut, 1.0e8);

    // Output Transformer (8K CT : 4R, Lp1=Lp2=16H, Ls=32mH, K=0.998)
    constexpr double lp1 = 16.0, lp2 = 16.0, ls = 0.032, kOt = 0.998;
    const double m12 = kOt * std::sqrt(lp1 * lp2);
    const double m1s = kOt * std::sqrt(lp1 * ls);
    const double m2s = kOt * std::sqrt(lp2 * ls);

    gMat_(kPOut1, kIlP1) += 1.0; gMat_(kBRaw, kIlP1) -= 1.0;
    gMat_(kIlP1, kPOut1) -= 1.0; gMat_(kIlP1, kBRaw) += 1.0; gMat_(kIlP1, kIlP1) += 140.0;

    gMat_(kBRaw, kIlP2) += 1.0;  gMat_(kPOut2, kIlP2) -= 1.0;
    gMat_(kIlP2, kBRaw) -= 1.0;  gMat_(kIlP2, kPOut2) += 1.0; gMat_(kIlP2, kIlP2) += 140.0;

    gMat_(kSpkOut, kIlS) -= 1.0;
    gMat_(kIlS, kSpkOut) += 1.0; gMat_(kIlS, kIlS) += 0.25;

    cMat(kIlP1, kIlP1) += lp1; cMat(kIlP1, kIlP2) += m12; cMat(kIlP1, kIlS) += m1s;
    cMat(kIlP2, kIlP1) += m12; cMat(kIlP2, kIlP2) += lp2; cMat(kIlP2, kIlS) += m2s;
    cMat(kIlS, kIlP1) += m1s;  cMat(kIlS, kIlP2) += m2s;  cMat(kIlS, kIlS) += ls;

    addR(kSpkOut, -1, 4.0);
    addR(kSpkOut, kKNfb, nfbOpenApplied_ ? 100.0e6 : 10.0e3);

    Mat<kNumVars, kNumVars> mBe{};
    for (std::size_t i = 0; i < kNumVars * kNumVars; ++i) {
        cDt_.data[i] = cMat.data[i] / dt;
        mBe.data[i] = cDt_.data[i] + gMat_.data[i];
    }
    mInv_ = invertMatrix<kNumVars>(mBe);
    refreshPortImpedance();

    // Precompute sparse non-zero structure of cDt_, active RHS rows, and active output rows
    numCdtNz_ = 0;
    std::array<bool, kNumVars> rowActive{};
    std::array<bool, kNumVars> outActive{};
    rowActive[kInNode] = true;
    outActive[kSpkOut] = true;
    for (int pIdx : kPtPos) outActive[static_cast<std::size_t>(pIdx)] = true;
    for (int pIdx : kPtNeg) outActive[static_cast<std::size_t>(pIdx)] = true;

    for (std::size_t r = 0; r < kNumVars; ++r) {
        for (std::size_t c = 0; c < kNumVars; ++c) {
            const double val = cDt_(r, c);
            if (std::abs(val) > 1.0e-30 && numCdtNz_ < cDtNz_.size()) {
                cDtNz_[numCdtNz_++] = SparseEntry{static_cast<uint8_t>(r), static_cast<uint8_t>(c), val};
                rowActive[r] = true;
                outActive[c] = true;
            }
        }
    }
    numActiveRhs_ = 0;
    for (std::size_t r = 0; r < kNumVars; ++r) {
        if (rowActive[r]) {
            activeRhsRows_[numActiveRhs_++] = static_cast<uint8_t>(r);
        }
    }
    numActiveOut_ = 0;
    for (std::size_t r = 0; r < kNumVars; ++r) {
        if (outActive[r]) {
            activeOutRows_[numActiveOut_++] = static_cast<uint8_t>(r);
        }
    }
}

void TubeMainAmp::refreshPortImpedance() noexcept {
    constexpr double iBraw = 315.0 / 1.0e-3;
    for (std::size_t r = 0; r < kNumVars; ++r) {
        xOcBias_[r] = mInv_(r, kBRaw) * iBraw;
    }
    // M^{-1} * P  (26 x 9): branch current I_b leaves kBrPos[b] (-1) and enters kBrNeg[b] (+1)
    for (std::size_t r = 0; r < kNumVars; ++r) {
        for (std::size_t b = 0; b < kNumBranches; ++b) {
            const auto pos = static_cast<std::size_t>(kBrPos[b]);
            const auto neg = static_cast<std::size_t>(kBrNeg[b]);
            mInvP_(r, b) = -mInv_(r, pos) + mInv_(r, neg);
        }
    }
    // Z_ports = Q * (M^{-1} * P)  (11 x 9)
    for (std::size_t p = 0; p < kNumPorts; ++p) {
        const auto pos = static_cast<std::size_t>(kPtPos[p]);
        const auto neg = static_cast<std::size_t>(kPtNeg[p]);
        for (std::size_t b = 0; b < kNumBranches; ++b) {
            zPorts_(p, b) = mInvP_(pos, b) - mInvP_(neg, b);
        }
    }
}

void TubeMainAmp::evalBranchCurrentsOnly(const Vec<kNumPorts>& v, Vec<kNumBranches>& outI) noexcept {
    auto triIp = [](double vpk, double vgk, const KorenTriodeParams& tp) noexcept -> double {
        if (vpk <= 0.0) return 0.0;
        const double rad = std::sqrt(tp.kvb + vpk * vpk);
        const double x = tp.kp * (1.0 / tp.mu + vgk / rad);
        const double sp = (x > 35.0) ? x : ((x < -35.0) ? std::exp(-35.0) : std::log1p(std::exp(x)));
        const double e1 = (vpk / tp.kp) * sp;
        return (e1 <= 0.0) ? 0.0 : (2.0 * std::pow(e1, tp.ex) / tp.kg1);
    };
    auto penI = [](double vpk, double vg2k, double vg1k, double& ip, double& ig2) noexcept {
        const double vg2 = std::max(vg2k, 1.0);
        const double x = kTube7189.kp * (1.0 / kTube7189.mu + vg1k / vg2);
        const double sp = (x > 35.0) ? x : ((x < -35.0) ? std::exp(-35.0) : std::log1p(std::exp(x)));
        const double e1 = (vg2 / kTube7189.kp) * sp;
        if (e1 <= 0.0) { ip = 0.0; ig2 = 0.0; return; }
        const double ePow = std::pow(e1, kTube7189.ex);
        ig2 = ePow / kTube7189.kg2;
        ip = (vpk > 0.0) ? ((ePow / kTube7189.kg1) * std::atan(vpk / kTube7189.kvb) * (1.0 + vpk / kTube7189.va)) : 0.0;
    };

    outI[0] = triIp(v[0], v[1], kTube12AX7);
    outI[1] = triIp(v[2], v[3], kTube12AX7);
    outI[2] = triIp(v[4], v[5], kTube6AV6);
    penI(v[6], v[7], v[8], outI[3], outI[4]);
    penI(v[9], v[7], v[10], outI[5], outI[6]);
    outI[7] = (v[8] > -0.2) ? evalDiode(v[8], 2000.0, kTubeGridDiode).current : 0.0;
    outI[8] = (v[10] > -0.2) ? evalDiode(v[10], 2000.0, kTubeGridDiode).current : 0.0;
}

void TubeMainAmp::evalBranchCurrentsAndJac(const Vec<kNumPorts>& v,
                                           Vec<kNumBranches>& outI,
                                           Mat<kNumBranches, kNumPorts>& outJ) noexcept {
    outI.fill(0.0);
    outJ.fill(0.0);

    const auto t1 = evalKorenTriode(v[0], v[1], kTube12AX7);
    outI[0] = t1.ip;
    outJ(0, 0) = t1.go;
    outJ(0, 1) = t1.gm;

    const auto t2 = evalKorenTriode(v[2], v[3], kTube12AX7);
    outI[1] = t2.ip;
    outJ(1, 2) = t2.go;
    outJ(1, 3) = t2.gm;

    const auto pi = evalKorenTriode(v[4], v[5], kTube6AV6);
    outI[2] = pi.ip;
    outJ(2, 4) = pi.go;
    outJ(2, 5) = pi.gm;

    const auto po1 = evalKorenPentode(v[6], v[7], v[8], kTube7189);
    outI[3] = po1.ip;
    outJ(3, 6) = po1.go;
    outJ(3, 7) = po1.gmG2;
    outJ(3, 8) = po1.gm;

    outI[4] = po1.ig2;
    outJ(4, 7) = po1.g2G2;
    outJ(4, 8) = po1.g2G1;

    const auto po2 = evalKorenPentode(v[9], v[7], v[10], kTube7189);
    outI[5] = po2.ip;
    outJ(5, 9) = po2.go;
    outJ(5, 7) = po2.gmG2;
    outJ(5, 10) = po2.gm;

    outI[6] = po2.ig2;
    outJ(6, 7) = po2.g2G2;
    outJ(6, 10) = po2.g2G1;

    if (v[8] > -0.2) {
        const auto dg1 = evalDiode(v[8], 2000.0, kTubeGridDiode);
        outI[7] = dg1.current;
        outJ(7, 8) = dg1.dIdv;
    }
    if (v[10] > -0.2) {
        const auto dg2 = evalDiode(v[10], 2000.0, kTubeGridDiode);
        outI[8] = dg2.current;
        outJ(8, 10) = dg2.dIdv;
    }
}

void TubeMainAmp::solveNewtonPorts(const Vec<kNumPorts>& vOc, Vec<kNumPorts>& v, Vec<kNumBranches>& outI) const noexcept {
    // Must stay tightly below ~100 uV 12AX7 T1 grid signal levels (e.g. quiet stops / release tails)
    constexpr double kNewtonTol = 1.0e-8;
    Vec<kNumBranches> iVec{};
    Mat<kNumBranches, kNumPorts> jI{};

    for (int it = 0; it < 16; ++it) {
        evalBranchCurrentsAndJac(v, iVec, jI);

        Vec<kNumPorts> res{};
        double maxRes = 0.0;
        for (std::size_t p = 0; p < kNumPorts; ++p) {
            double zi = 0.0;
            for (std::size_t b = 0; b < kNumBranches; ++b) {
                zi += zPorts_(p, b) * iVec[b];
            }
            res[p] = v[p] - vOc[p] - zi;
            maxRes = std::max(maxRes, std::abs(res[p]));
        }
        if (maxRes < kNewtonTol) {
            outI = iVec;
            return;
        }

        // Exact sparse column accumulation: jMat = I - Z_ports * jI
        Mat<kNumPorts, kNumPorts> jMat = Mat<kNumPorts, kNumPorts>::identity();
        const double j00 = jI(0, 0), j01 = jI(0, 1);
        const double j12 = jI(1, 2), j13 = jI(1, 3);
        const double j24 = jI(2, 4), j25 = jI(2, 5);
        const double j36 = jI(3, 6), j37 = jI(3, 7), j47 = jI(4, 7), j57 = jI(5, 7), j67 = jI(6, 7);
        const double j38 = jI(3, 8), j48 = jI(4, 8), j78 = jI(7, 8);
        const double j59 = jI(5, 9);
        const double j5a = jI(5, 10), j6a = jI(6, 10), j8a = jI(8, 10);
        for (std::size_t r = 0; r < kNumPorts; ++r) {
            jMat(r, 0)  -= zPorts_(r, 0) * j00;
            jMat(r, 1)  -= zPorts_(r, 0) * j01;
            jMat(r, 2)  -= zPorts_(r, 1) * j12;
            jMat(r, 3)  -= zPorts_(r, 1) * j13;
            jMat(r, 4)  -= zPorts_(r, 2) * j24;
            jMat(r, 5)  -= zPorts_(r, 2) * j25;
            jMat(r, 6)  -= zPorts_(r, 3) * j36;
            jMat(r, 7)  -= zPorts_(r, 3) * j37 + zPorts_(r, 4) * j47 + zPorts_(r, 5) * j57 + zPorts_(r, 6) * j67;
            jMat(r, 8)  -= zPorts_(r, 3) * j38 + zPorts_(r, 4) * j48 + zPorts_(r, 7) * j78;
            jMat(r, 9)  -= zPorts_(r, 5) * j59;
            jMat(r, 10) -= zPorts_(r, 5) * j5a + zPorts_(r, 6) * j6a + zPorts_(r, 8) * j8a;
        }

        Vec<kNumPorts> negRes{};
        for (std::size_t p = 0; p < kNumPorts; ++p) {
            negRes[p] = -res[p];
        }
        const Vec<kNumPorts> dv = solveLinear<kNumPorts>(jMat, negRes);

        auto gridStep = [&](double vg, double dvg) noexcept {
            const double lim = (vg > -0.5 || vg + dvg > 0.1) ? 0.35 : ((vg > -12.0) ? 2.5 : 40.0);
            return std::abs(dvg) / lim;
        };
        const double maxRatio = std::max({
            1.0e-12,
            gridStep(v[1], dv[1]), gridStep(v[3], dv[3]), gridStep(v[5], dv[5]),
            gridStep(v[8], dv[8]), gridStep(v[10], dv[10]),
            std::abs(dv[0]) / 25.0, std::abs(dv[2]) / 25.0, std::abs(dv[4]) / 25.0,
            std::abs(dv[6]) / 50.0, std::abs(dv[7]) / 25.0, std::abs(dv[9]) / 50.0
        });
        double sc = std::min(1.0, 1.0 / maxRatio);

        // Take full damped step directly when smooth and check convergence without extra Jacobian
        if (sc == 1.0 && maxRes < 2.0) {
            for (std::size_t p = 0; p < kNumPorts; ++p) {
                v[p] += dv[p];
            }
            evalBranchCurrentsOnly(v, iVec);
            double nextMax = 0.0;
            for (std::size_t p = 0; p < kNumPorts; ++p) {
                double zi = 0.0;
                for (std::size_t b = 0; b < kNumBranches; ++b) {
                    zi += zPorts_(p, b) * iVec[b];
                }
                nextMax = std::max(nextMax, std::abs(v[p] - vOc[p] - zi));
            }
            if (nextMax < kNewtonTol) {
                outI = iVec;
                return;
            }
            continue;
        }

        // Backtracking line search
        for (int bt = 0; bt < 6; ++bt) {
            Vec<kNumPorts> vCand{};
            for (std::size_t p = 0; p < kNumPorts; ++p) {
                vCand[p] = v[p] + sc * dv[p];
            }
            Vec<kNumBranches> iCand{};
            evalBranchCurrentsOnly(vCand, iCand);
            double candRes = 0.0;
            for (std::size_t p = 0; p < kNumPorts; ++p) {
                double zi = 0.0;
                for (std::size_t b = 0; b < kNumBranches; ++b) {
                    zi += zPorts_(p, b) * iCand[b];
                }
                candRes = std::max(candRes, std::abs(vCand[p] - vOc[p] - zi));
            }
            if (candRes < maxRes || sc < 1.0e-3) {
                v = vCand;
                if (candRes < kNewtonTol) {
                    outI = iCand;
                    return;
                }
                break;
            }
            sc *= 0.5;
        }
    }
    outI = iVec;
}

void TubeMainAmp::solveDcInit() noexcept {
    Mat<kNumVars, kNumVars> gDc = gMat_;
    for (std::size_t i = 0; i < kNumVars; ++i) {
        gDc(i, i) += 1.0e-12;
    }
    const Mat<kNumVars, kNumVars> gInv = invertMatrix<kNumVars>(gDc);

    Mat<kNumVars, kNumBranches> gInvP{};
    for (std::size_t r = 0; r < kNumVars; ++r) {
        for (std::size_t b = 0; b < kNumBranches; ++b) {
            gInvP(r, b) = -gInv(r, static_cast<std::size_t>(kBrPos[b])) + gInv(r, static_cast<std::size_t>(kBrNeg[b]));
        }
    }
    Mat<kNumPorts, kNumBranches> zDc{};
    for (std::size_t p = 0; p < kNumPorts; ++p) {
        for (std::size_t b = 0; b < kNumBranches; ++b) {
            zDc(p, b) = gInvP(static_cast<std::size_t>(kPtPos[p]), b) - gInvP(static_cast<std::size_t>(kPtNeg[p]), b);
        }
    }

    constexpr double iBraw = 315.0 / 1.0e-3;
    Vec<kNumVars> xOc0{};
    for (std::size_t r = 0; r < kNumVars; ++r) {
        xOc0[r] = gInv(r, kBRaw) * iBraw;
    }
    Vec<kNumPorts> vOc{};
    for (std::size_t p = 0; p < kNumPorts; ++p) {
        vOc[p] = xOc0[static_cast<std::size_t>(kPtPos[p])] - xOc0[static_cast<std::size_t>(kPtNeg[p])];
    }

    const auto& op = spice_tables::kStage5MainAmpOp;
    Vec<kNumPorts> v = {
        op.v_ps1 - op.v_ks1,
        op.v_gs1 - op.v_ks1,
        op.v_ps2 - op.v_ks2,
        op.v_gs2 - op.v_ks2,
        op.v_ppi - op.v_kpi,
        op.v_gpi - op.v_kpi,
        op.v_pout1 - op.v_kout,
        op.v_bpre - op.v_kout,
        op.v_gout1 - op.v_kout,
        op.v_pout1 - op.v_kout,
        op.v_gout2 - op.v_kout,
    };

    Vec<kNumBranches> iDc{};
    Mat<kNumBranches, kNumPorts> jI{};
    for (int it = 0; it < 25; ++it) {
        evalBranchCurrentsAndJac(v, iDc, jI);
        Vec<kNumPorts> res{};
        double maxRes = 0.0;
        for (std::size_t p = 0; p < kNumPorts; ++p) {
            double zi = 0.0;
            for (std::size_t b = 0; b < kNumBranches; ++b) {
                zi += zDc(p, b) * iDc[b];
            }
            res[p] = v[p] - vOc[p] - zi;
            maxRes = std::max(maxRes, std::abs(res[p]));
        }
        if (maxRes < 1.0e-7) break;

        Mat<kNumPorts, kNumPorts> jMat = Mat<kNumPorts, kNumPorts>::identity();
        for (std::size_t r = 0; r < kNumPorts; ++r) {
            for (std::size_t c = 0; c < kNumPorts; ++c) {
                double prod = 0.0;
                for (std::size_t b = 0; b < kNumBranches; ++b) {
                    prod += zDc(r, b) * jI(b, c);
                }
                jMat(r, c) -= prod;
            }
        }
        Vec<kNumPorts> negRes{};
        for (std::size_t p = 0; p < kNumPorts; ++p) negRes[p] = -res[p];
        const Vec<kNumPorts> dv = solveLinear<kNumPorts>(jMat, negRes);
        double maxAll = 1.0e-12;
        for (double dval : dv) maxAll = std::max(maxAll, std::abs(dval));
        const double sc = std::min(1.0, 10.0 / maxAll);
        for (std::size_t p = 0; p < kNumPorts; ++p) v[p] += sc * dv[p];
    }

    Mat<kNumBranches, kNumPorts> jDummy{};
    evalBranchCurrentsAndJac(v, iDc, jDummy);

    for (std::size_t r = 0; r < kNumVars; ++r) {
        double acc = xOc0[r];
        for (std::size_t b = 0; b < kNumBranches; ++b) {
            acc += gInvP(r, b) * iDc[b];
        }
        x_[r] = acc;
    }
    vPorts_ = v;
    vPrevPorts_ = v;
}

void TubeMainAmp::prepare(double sampleRateOs, double initialRCdsOhms, bool nfbOpen) noexcept {
    sampleRateOs_ = std::max(16000.0, sampleRateOs);
    const double rClamped = std::clamp(initialRCdsOhms, 5000.0, 2.0e6);
    gCdsTarget_ = 1.0 / rClamped;
    gCdsCurrent_ = gCdsTarget_;
    gCdsApplied_ = gCdsTarget_;
    nfbOpen_ = nfbOpen;
    nfbOpenApplied_ = nfbOpen;
    buildMatrices();
    reset();
}

void TubeMainAmp::reset() noexcept {
    solveDcInit();
    cdsUpdateCounter_ = 0;
}

void TubeMainAmp::setExpressionNormalized(double expr01) noexcept {
    directCdsMode_ = false;
    const double u = std::clamp(expr01, 0.0, 1.0);
    // Optical CdS curve: R = 2 MOhm at heel (0.0) -> ~20 kOhm mid -> 5 kOhm at toe (1.0)
    constexpr double gMin = 1.0 / 2.0e6;
    constexpr double gMax = 1.0 / 5.0e3;
    gCdsTarget_ = gMin + (gMax - gMin) * std::pow(u, 2.2);
}

void TubeMainAmp::setDirectRCdsOhms(double rCdsOhms, bool immediate) noexcept {
    directCdsMode_ = true;
    const double rClamped = std::clamp(rCdsOhms, 5000.0, 2.0e6);
    gCdsTarget_ = 1.0 / rClamped;
    if (immediate) {
        gCdsCurrent_ = gCdsTarget_;
    }
}

void TubeMainAmp::setNfbOpen(bool nfbOpen) noexcept {
    nfbOpen_ = nfbOpen;
}

void TubeMainAmp::stepExpressionLagOnly() noexcept {
    if (directCdsMode_ || std::abs(gCdsTarget_ - gCdsCurrent_) <= 1.0e-12) {
        gCdsCurrent_ = gCdsTarget_;
    } else {
        const double tau = (gCdsTarget_ > gCdsCurrent_) ? 0.025 : 0.065;
        const double alpha = 1.0 / (sampleRateOs_ * tau + 1.0);
        const double logNext = std::log(gCdsCurrent_) + alpha * (std::log(gCdsTarget_) - std::log(gCdsCurrent_));
        gCdsCurrent_ = std::exp(logNext);
    }
    if (--cdsUpdateCounter_ <= 0) {
        cdsUpdateCounter_ = 16;
        gCdsApplied_ = gCdsCurrent_;
    }
}

double TubeMainAmp::processSample(double vIn) noexcept {
    // Update CdS optical lag & rank-1 Sherman-Morrison every 16-sample control tick
    if (directCdsMode_ || std::abs(gCdsTarget_ - gCdsCurrent_) <= 1.0e-12) {
        gCdsCurrent_ = gCdsTarget_;
    } else {
        const double tau = (gCdsTarget_ > gCdsCurrent_) ? 0.025 : 0.065;
        const double alpha = 1.0 / (sampleRateOs_ * tau + 1.0);
        const double logNext = std::log(gCdsCurrent_) + alpha * (std::log(gCdsTarget_) - std::log(gCdsCurrent_));
        gCdsCurrent_ = std::exp(logNext);
    }

    if (--cdsUpdateCounter_ <= 0) {
        cdsUpdateCounter_ = 16;
        bool portsDirty = false;
        if (std::abs(gCdsCurrent_ - gCdsApplied_) > 1.0e-8) {
            const double deltaG = gCdsCurrent_ - gCdsApplied_;
            gCdsApplied_ = gCdsCurrent_;
            Vec<kNumVars> uCds{};
            uCds[kExpIn] = 1.0;
            uCds[kNCdsTop] = -1.0;
            shermanMorrisonUpdate<kNumVars>(mInv_, uCds, uCds, deltaG);
            portsDirty = true;
        }
        if (nfbOpen_ != nfbOpenApplied_) {
            const double gOld = nfbOpenApplied_ ? 1.0e-8 : 1.0e-4;
            const double gNew = nfbOpen_ ? 1.0e-8 : 1.0e-4;
            nfbOpenApplied_ = nfbOpen_;
            Vec<kNumVars> uNfb{};
            uNfb[kSpkOut] = 1.0;
            uNfb[kKNfb] = -1.0;
            shermanMorrisonUpdate<kNumVars>(mInv_, uNfb, uNfb, gNew - gOld);
            portsDirty = true;
        }
        if (portsDirty) {
            refreshPortImpedance();
        }
    }

    Vec<kNumVars> rhs{};
    for (std::size_t k = 0; k < numCdtNz_; ++k) {
        const auto& e = cDtNz_[k];
        rhs[e.row] += e.val * x_[e.col];
    }
    rhs[kInNode] += vIn / 1.0e3;

    Vec<kNumVars> xOc = xOcBias_;
    for (std::size_t idx = 0; idx < numActiveRhs_; ++idx) {
        const std::size_t c = activeRhsRows_[idx];
        const double rVal = rhs[c];
        for (std::size_t oi = 0; oi < numActiveOut_; ++oi) {
            const std::size_t r = activeOutRows_[oi];
            xOc[r] += mInv_(r, c) * rVal;
        }
    }

    Vec<kNumPorts> vOc{};
    for (std::size_t p = 0; p < kNumPorts; ++p) {
        vOc[p] = xOc[static_cast<std::size_t>(kPtPos[p])] - xOc[static_cast<std::size_t>(kPtNeg[p])];
    }

    // First-order predictor warm start (only take extrapolated guess when step is small/smooth)
    Vec<kNumPorts> vGuess{};
    for (std::size_t p = 0; p < kNumPorts; ++p) {
        const double dvp = std::clamp(vPorts_[p] - vPrevPorts_[p], -2.0, 2.0);
        vGuess[p] = vPorts_[p] + dvp;
    }
    vPrevPorts_ = vPorts_;
    vPorts_ = vGuess;

    Vec<kNumBranches> iNl{};
    solveNewtonPorts(vOc, vPorts_, iNl);

    for (std::size_t oi = 0; oi < numActiveOut_; ++oi) {
        const std::size_t r = activeOutRows_[oi];
        double acc = xOc[r];
        for (std::size_t b = 0; b < kNumBranches; ++b) {
            acc += mInvP_(r, b) * iNl[b];
        }
        x_[r] = acc;
    }
    return x_[kSpkOut];
}

} // namespace et5m::dsp
