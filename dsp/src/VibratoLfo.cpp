#include "et5m/VibratoLfo.hpp"

#include <algorithm>
#include <cmath>

namespace et5m::dsp {

namespace {

constexpr std::array<int, 6> kIdxQ = {10, 11, 12, 13, 14, 15};

} // namespace

void VibratoLfo::buildMatrices() noexcept {
    constexpr double dt = 1.0 / kLfoRateHz;
    Mat<16, 16> gMat{};
    cMat_.fill(0.0);

    auto addG = [&](int a, int b, double g) noexcept {
        if (a >= 0) gMat(static_cast<std::size_t>(a), static_cast<std::size_t>(a)) += g;
        if (b >= 0) gMat(static_cast<std::size_t>(b), static_cast<std::size_t>(b)) += g;
        if (a >= 0 && b >= 0) {
            gMat(static_cast<std::size_t>(a), static_cast<std::size_t>(b)) -= g;
            gMat(static_cast<std::size_t>(b), static_cast<std::size_t>(a)) -= g;
        }
    };
    auto addR = [&](int a, int b, double r) noexcept { addG(a, b, 1.0 / r); };
    auto addC = [&](int a, int b, double c) noexcept {
        if (a >= 0) cMat_(static_cast<std::size_t>(a), static_cast<std::size_t>(a)) += c;
        if (b >= 0) cMat_(static_cast<std::size_t>(b), static_cast<std::size_t>(b)) += c;
        if (a >= 0 && b >= 0) {
            cMat_(static_cast<std::size_t>(a), static_cast<std::size_t>(b)) -= c;
            cMat_(static_cast<std::size_t>(b), static_cast<std::size_t>(a)) -= c;
        }
    };

    const auto& p = kQgePnpNominal;
    addR(kNodeVr, -1, 80.0);
    addC(kNodeVr, -1, 200.0e-6);
    addR(kNodeVc, kNodeVr, 10.0e3);
    addR(kNodeVe, -1, 2.0e3);
    addC(kNodeVe, -1, 100.0e-6);
    addR(kNodeVb, kNodeVr, 100.0e3);
    addR(kNodeVb, -1, 15.0e3);
    addC(kNodeVc, kNodeN1, 0.4e-6);
    gP1Current_ = 1.0 / (10000.0 + rVrOhms_);
    addG(kNodeN1, -1, gP1Current_);
    addC(kNodeN1, kNodeN2, 0.3e-6);
    addR(kNodeN2, -1, 40.0e3);
    addC(kNodeN2, kNodeVb, 0.4e-6);
    addR(kNodeEb, -1, 2.0e3);
    addC(kNodeNpot, kNodeEb, 100.0e-6);
    addR(kNodeNpot, kNodeVw, 1.5e3);
    addR(kNodeVw, -1, 1.5e3);
    addR(kNodeVw, -1, 2.0e3);
    addC(kNodeVw, -1, 10.0e-6);
    addR(kNodeVw, kNodeNtre, 15.0e3);
    addC(kNodeNtre, -1, 3.0e-6);

    addR(kNodeVc, kNodeCoi, p.rc);
    addR(kNodeVb, kNodeBoi, p.rb);
    addR(kNodeVe, kNodeEoi, p.re);
    addR(kNodeVr, kNodeCbi, p.rc);
    addR(kNodeVc, kNodeBbi, p.rb);
    addR(kNodeEb, kNodeEbi, p.re);

    Mat<16, 16> mBe{};
    for (std::size_t i = 0; i < 16 * 16; ++i) {
        cDt_.data[i] = cMat_.data[i] / dt;
        mBe.data[i] = cDt_.data[i] + gMat.data[i];
    }
    mInv_ = invertMatrix<16>(mBe);
    for (std::size_t r = 0; r < 6; ++r) {
        for (std::size_t c = 0; c < 6; ++c) {
            z6_(r, c) = mInv_(static_cast<std::size_t>(kIdxQ[r]), static_cast<std::size_t>(kIdxQ[c]));
        }
    }
}

void VibratoLfo::solveGp6(const Mat<6, 6>& z6, const Vec<6>& xOc6, Vec<6>& x6, Vec<6>& outCur) noexcept {
    const auto& p = kQgePnpNominal;
    for (int it = 0; it < 20; ++it) {
        const auto gpO = evalGpPnp(x6[2] - x6[1], x6[0] - x6[1], p);
        const auto gpB = evalGpPnp(x6[5] - x6[4], x6[3] - x6[4], p);
        const Vec<6> cur = {gpO.ic, gpO.ib, -gpO.ie, gpB.ic, gpB.ib, -gpB.ie};

        Vec<6> res{};
        double maxRes = 0.0;
        for (std::size_t r = 0; r < 6; ++r) {
            double zc = 0.0;
            for (std::size_t c = 0; c < 6; ++c) {
                zc += z6(r, c) * cur[c];
            }
            res[r] = x6[r] - xOc6[r] - zc;
            maxRes = std::max(maxRes, std::abs(res[r]));
        }
        if (maxRes < 1.0e-8) {
            outCur = cur;
            return;
        }

        // Exact analytical 6x6 Jacobian of cur wrt x6
        Mat<6, 6> jCur{};
        jCur(0, 0) = gpO.dicDvcb;
        jCur(0, 1) = -(gpO.dicDveb + gpO.dicDvcb);
        jCur(0, 2) = gpO.dicDveb;
        jCur(1, 0) = gpO.dibDvcb;
        jCur(1, 1) = -(gpO.dibDveb + gpO.dibDvcb);
        jCur(1, 2) = gpO.dibDveb;
        jCur(2, 0) = -(gpO.dicDvcb + gpO.dibDvcb);
        jCur(2, 1) = gpO.dicDveb + gpO.dicDvcb + gpO.dibDveb + gpO.dibDvcb;
        jCur(2, 2) = -(gpO.dicDveb + gpO.dibDveb);

        jCur(3, 3) = gpB.dicDvcb;
        jCur(3, 4) = -(gpB.dicDveb + gpB.dicDvcb);
        jCur(3, 5) = gpB.dicDveb;
        jCur(4, 3) = gpB.dibDvcb;
        jCur(4, 4) = -(gpB.dibDveb + gpB.dibDvcb);
        jCur(4, 5) = gpB.dibDveb;
        jCur(5, 3) = -(gpB.dicDvcb + gpB.dibDvcb);
        jCur(5, 4) = gpB.dicDveb + gpB.dicDvcb + gpB.dibDveb + gpB.dibDvcb;
        jCur(5, 5) = -(gpB.dicDveb + gpB.dibDveb);

        Mat<6, 6> jMat = Mat<6, 6>::identity();
        for (std::size_t r = 0; r < 6; ++r) {
            for (std::size_t c = 0; c < 6; ++c) {
                double prod = 0.0;
                for (std::size_t k = 0; k < 6; ++k) {
                    prod += z6(r, k) * jCur(k, c);
                }
                jMat(r, c) -= prod;
            }
        }
        Vec<6> negRes{};
        for (std::size_t r = 0; r < 6; ++r) {
            negRes[r] = -res[r];
        }
        const Vec<6> dx = solveLinear<6>(jMat, negRes);
        double maxDx = 1.0e-12;
        for (double v : dx) {
            maxDx = std::max(maxDx, std::abs(v));
        }
        const double sc = std::min(1.0, 0.03 / maxDx);
        for (std::size_t i = 0; i < 6; ++i) {
            x6[i] += sc * dx[i];
        }
    }
    const auto gpO = evalGpPnp(x6[2] - x6[1], x6[0] - x6[1], p);
    const auto gpB = evalGpPnp(x6[5] - x6[4], x6[3] - x6[4], p);
    outCur = {gpO.ic, gpO.ib, -gpO.ie, gpB.ic, gpB.ib, -gpB.ie};
}

void VibratoLfo::solveDcInit() noexcept {
    Mat<16, 16> gDc{};
    auto addG = [&](int a, int b, double g) noexcept {
        if (a >= 0) gDc(static_cast<std::size_t>(a), static_cast<std::size_t>(a)) += g;
        if (b >= 0) gDc(static_cast<std::size_t>(b), static_cast<std::size_t>(b)) += g;
        if (a >= 0 && b >= 0) {
            gDc(static_cast<std::size_t>(a), static_cast<std::size_t>(b)) -= g;
            gDc(static_cast<std::size_t>(b), static_cast<std::size_t>(a)) -= g;
        }
    };
    auto addR = [&](int a, int b, double r) noexcept { addG(a, b, 1.0 / r); };
    const auto& p = kQgePnpNominal;
    for (std::size_t i = 0; i < 16; ++i) {
        gDc(i, i) = 1.0e-12;
    }
    addR(kNodeVr, -1, 80.0);
    addR(kNodeVc, kNodeVr, 10.0e3);
    addR(kNodeVe, -1, 2.0e3);
    addR(kNodeVb, kNodeVr, 100.0e3);
    addR(kNodeVb, -1, 15.0e3);
    addG(kNodeN1, -1, gP1Current_);
    addR(kNodeN2, -1, 40.0e3);
    addR(kNodeEb, -1, 2.0e3);
    addR(kNodeNpot, kNodeVw, 1.5e3);
    addR(kNodeVw, -1, 1.5e3);
    addR(kNodeVw, -1, 2.0e3);
    addR(kNodeVw, kNodeNtre, 15.0e3);
    addR(kNodeVc, kNodeCoi, p.rc);
    addR(kNodeVb, kNodeBoi, p.rb);
    addR(kNodeVe, kNodeEoi, p.re);
    addR(kNodeVr, kNodeCbi, p.rc);
    addR(kNodeVc, kNodeBbi, p.rb);
    addR(kNodeEb, kNodeEbi, p.re);

    const Mat<16, 16> gInv = invertMatrix<16>(gDc);
    Mat<6, 6> zDc{};
    for (std::size_t r = 0; r < 6; ++r) {
        for (std::size_t c = 0; c < 6; ++c) {
            zDc(r, c) = gInv(static_cast<std::size_t>(kIdxQ[r]), static_cast<std::size_t>(kIdxQ[c]));
        }
    }
    Vec<16> xOc0{};
    const double iVr = -12.0 / 80.0;
    for (std::size_t r = 0; r < 16; ++r) {
        xOc0[r] = gInv(r, kNodeVr) * iVr;
    }
    Vec<6> xOc6{};
    for (std::size_t i = 0; i < 6; ++i) {
        xOc6[i] = xOc0[static_cast<std::size_t>(kIdxQ[i])];
    }
    Vec<6> x6 = {-5.2, -1.40, -1.25, -11.9, -5.2, -5.05};
    Vec<6> cur0{};
    solveGp6(zDc, xOc6, x6, cur0);
    for (std::size_t r = 0; r < 16; ++r) {
        double sum = xOc0[r];
        for (std::size_t c = 0; c < 6; ++c) {
            sum += gInv(r, static_cast<std::size_t>(kIdxQ[c])) * cur0[c];
        }
        x_[r] = sum;
    }
}

void VibratoLfo::prepare(double sampleRateOs, double rateScale) noexcept {
    sampleRateOs_ = std::max(16000.0, sampleRateOs);
    rateScale_ = std::clamp(rateScale, 0.25, 2.0);
    buildMatrices();
    reset();
}

void VibratoLfo::reset() noexcept {
    solveDcInit();
    tickTimeSec_ = 0.0;
    lfoPhase_ = 0.0;
    // Warm up 1.1 s (2200 ticks at 2000 Hz) with startup kick to enter steady limit cycle immediately
    constexpr int kWarmupTicks = 2200;
    for (int k = 0; k < kWarmupTicks; ++k) {
        (void)stepLfoTick(static_cast<double>(k) / kLfoRateHz);
    }
    tickTimeSec_ = static_cast<double>(kWarmupTicks) / kLfoRateHz;
    vwPrev_ = x_[kNodeVw];
    vwCurr_ = x_[kNodeVw];
}

void VibratoLfo::setSpeedNormalized(double speed01) noexcept {
    const double s = std::clamp(speed01, 0.0, 1.0);
    setSpeedResistorOhms(50000.0 * (1.0 - s));
}

void VibratoLfo::setSpeedResistorOhms(double rVrOhms) noexcept {
    const double clamped = std::clamp(rVrOhms, 0.0, 50000.0);
    if (std::abs(clamped - rVrOhms_) < 0.1) {
        return;
    }
    rVrOhms_ = clamped;
    const double gNew = 1.0 / (10000.0 + rVrOhms_);
    const double deltaG = gNew - gP1Current_;
    gP1Current_ = gNew;
    Vec<16> u{};
    u[kNodeN1] = 1.0;
    shermanMorrisonUpdate<16>(mInv_, u, u, deltaG);
    for (std::size_t r = 0; r < 6; ++r) {
        for (std::size_t c = 0; c < 6; ++c) {
            z6_(r, c) = mInv_(static_cast<std::size_t>(kIdxQ[r]), static_cast<std::size_t>(kIdxQ[c]));
        }
    }
}

double VibratoLfo::stepLfoTick(double tSec) noexcept {
    Vec<16> rhs{};
    for (std::size_t r = 0; r < 16; ++r) {
        double acc = 0.0;
        const std::size_t rowOff = r * 16;
        for (std::size_t c = 0; c < 16; ++c) {
            acc += cDt_.data[rowOff + c] * x_[c];
        }
        rhs[r] = acc;
    }
    rhs[kNodeVr] += -12.0 / 80.0;
    if (tSec >= 0.005 && tSec <= 0.012) {
        rhs[kNodeVc] += 100.0e-6;
    }

    Vec<16> xOc{};
    for (std::size_t r = 0; r < 16; ++r) {
        double acc = 0.0;
        const std::size_t rowOff = r * 16;
        for (std::size_t c = 0; c < 16; ++c) {
            acc += mInv_.data[rowOff + c] * rhs[c];
        }
        xOc[r] = acc;
    }

    Vec<6> xOc6{};
    Vec<6> x6{};
    for (std::size_t i = 0; i < 6; ++i) {
        const auto ni = static_cast<std::size_t>(kIdxQ[i]);
        xOc6[i] = xOc[ni];
        x6[i] = x_[ni];
    }

    Vec<6> cur{};
    solveGp6(z6_, xOc6, x6, cur);

    for (std::size_t r = 0; r < 16; ++r) {
        double acc = xOc[r];
        for (std::size_t c = 0; c < 6; ++c) {
            acc += mInv_(r, static_cast<std::size_t>(kIdxQ[c])) * cur[c];
        }
        x_[r] = acc;
    }
    return x_[kNodeVw];
}

void VibratoLfo::processSample(bool vibratoOn, double& outVibVolts, double& outFmCents) noexcept {
    lfoPhase_ += (kLfoRateHz * rateScale_) / sampleRateOs_;
    if (lfoPhase_ >= 1.0) {
        lfoPhase_ -= 1.0;
        vwPrev_ = vwCurr_;
        tickTimeSec_ += 1.0 / kLfoRateHz;
        vwCurr_ = stepLfoTick(tickTimeSec_);
    }
    const double vw = vwPrev_ + lfoPhase_ * (vwCurr_ - vwPrev_);
    outVibVolts = vw;
    outFmCents = vibratoOn ? (kHartleyFmCentsPerVolt * vw) : 0.0;
}

} // namespace et5m::dsp
