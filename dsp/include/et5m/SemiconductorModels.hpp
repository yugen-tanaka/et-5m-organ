#pragma once

#include <algorithm>
#include <cmath>

namespace et5m::dsp {

// Thermal voltage at ngspice nominal TNOM = 27 C (300.15 K)
inline constexpr double kBoltzmann = 1.38064852e-23;
inline constexpr double kElectronCharge = 1.60217662e-19;
inline constexpr double kNominalTempK = 300.15;
inline constexpr double kThermalVoltage = kBoltzmann * kNominalTempK / kElectronCharge;

struct GummelPoonParams {
    double isA{2.0e-6};
    double bf{80.0};
    double br{5.0};
    double vaf{40.0};
    double ikf{25.0e-3};
    double ise{0.1e-6};
    double ne{1.8};
    double rb{100.0};
    double rc{10.0};
    double re{2.0};
};

inline constexpr GummelPoonParams kQgePnpNominal{};

struct GummelPoonEval {
    double ic{0.0};
    double ib{0.0};
    double ie{0.0};
    double dicDveb{0.0};
    double dicDvcb{0.0};
    double dibDveb{0.0};
    double dibDvcb{0.0};
};

inline GummelPoonEval evalGpPnp(double veb, double vcb, const GummelPoonParams& p = kQgePnpNominal) noexcept {
    constexpr double invVt = 1.0 / kThermalVoltage;
    const double invNeVt = 1.0 / (p.ne * kThermalVoltage);

    const double aE = std::clamp(veb * invVt, -40.0, 45.0);
    const double aC = std::clamp(vcb * invVt, -40.0, 45.0);
    const double aLe = std::clamp(veb * invNeVt, -40.0, 45.0);

    const double expE = std::exp(aE);
    const double expC = std::exp(aC);
    const double expLe = std::exp(aLe);

    const double ifw = p.isA * (expE - 1.0);
    const double irv = p.isA * (expC - 1.0);
    const double ile = p.ise * (expLe - 1.0);

    const double difwDve = (veb * invVt > -40.0 && veb * invVt < 45.0) ? (p.isA * invVt * expE) : 0.0;
    const double dirvDvc = (vcb * invVt > -40.0 && vcb * invVt < 45.0) ? (p.isA * invVt * expC) : 0.0;
    const double dileDve = (veb * invNeVt > -40.0 && veb * invNeVt < 45.0) ? (p.ise * invNeVt * expLe) : 0.0;

    const double q1Den = 1.0 - vcb / p.vaf;
    const double q1 = 1.0 / std::max(0.1, q1Den);
    const double dq1Dvc = (q1Den > 0.1) ? (q1 * q1 / p.vaf) : 0.0;

    const double termIfw = std::max(0.0, ifw / p.ikf);
    const double sQ2 = std::sqrt(1.0 + 4.0 * termIfw);
    const double qbRaw = 0.5 * q1 * (1.0 + sQ2);
    const double qb = std::max(1.0e-6, qbRaw);
    const double dqbDve = (ifw > 0.0 && qbRaw > 1.0e-6) ? (0.5 * q1 * (2.0 / (p.ikf * sQ2)) * difwDve) : 0.0;
    const double dqbDvc = (qbRaw > 1.0e-6) ? (0.5 * dq1Dvc * (1.0 + sQ2)) : 0.0;

    const double invQb = 1.0 / qb;
    const double invQb2 = invQb * invQb;
    const double ic = (ifw - irv) * invQb - irv / p.br;
    const double ib = ifw / p.bf + ile + irv / p.br;

    GummelPoonEval res;
    res.ic = ic;
    res.ib = ib;
    res.ie = ic + ib;
    res.dicDveb = (difwDve * qb - (ifw - irv) * dqbDve) * invQb2;
    res.dicDvcb = (-dirvDvc * qb - (ifw - irv) * dqbDvc) * invQb2 - dirvDvc / p.br;
    res.dibDveb = difwDve / p.bf + dileDve;
    res.dibDvcb = dirvDvc / p.br;
    return res;
}

struct DiodeParams {
    double isA{2.0e-6};
    double n{1.45};
    double rs{42.0};
};

inline constexpr DiodeParams kDoa91Nominal{2.0e-6, 1.45, 42.0};
inline constexpr DiodeParams kTubeGridDiode{1.0e-9, 1.50, 20.0};

struct DiodeEval {
    double current{0.0};
    double dIdv{0.0};
};

/**
 * Exact Shockley diode + bulk RS + external series resistor current and derivative.
 * Matches stage4_pedal_eval.py diode_current (including -IS reverse leakage for v_diff <= 0).
 */
inline DiodeEval evalDiode(double vDiff, double rSeriesExt, const DiodeParams& d = kDoa91Nominal) noexcept {
    const double diVt = d.n * kThermalVoltage;
    if (vDiff <= 0.0) {
        const double arg = std::max(-40.0, vDiff / diVt);
        const double expA = std::exp(arg);
        const double i = d.isA * (expA - 1.0);
        const double g = (vDiff / diVt > -40.0) ? (d.isA / diVt) * expA : 0.0;
        return {i, g};
    }
    const double rTot = d.rs + rSeriesExt;
    double vd = std::min(vDiff, 0.5);
    for (int it = 0; it < 16; ++it) {
        const double arg = std::clamp(vd / diVt, -40.0, 45.0);
        const double expA = std::exp(arg);
        const double iD = d.isA * (expA - 1.0);
        const double f = vd + rTot * iD - vDiff;
        const double df = 1.0 + rTot * (d.isA / diVt) * expA;
        const double step = std::clamp(f / df, -0.1, 0.1);
        vd -= step;
        if (std::abs(f) < 1.0e-9) {
            break;
        }
    }
    const double iOut = std::max(0.0, (vDiff - vd) / rTot);
    const double expA = std::exp(std::clamp(vd / diVt, -40.0, 45.0));
    const double gJ = (d.isA / diVt) * expA;
    const double gTot = gJ / (1.0 + rTot * gJ);
    return {iOut, gTot};
}

struct KorenTriodeParams {
    double mu;
    double ex;
    double kg1;
    double kp;
    double kvb;
    double ccg;
    double cgp;
    double ccp;
};

inline constexpr KorenTriodeParams kTube12AX7{100.0, 1.40, 840.0, 600.0, 300.0, 1.6e-12, 1.7e-12, 0.46e-12};
inline constexpr KorenTriodeParams kTube6AV6{100.0, 1.40, 840.0, 600.0, 300.0, 2.2e-12, 2.0e-12, 0.80e-12};
inline constexpr KorenTriodeParams kTube6BM8T{70.0, 1.35, 250.0, 350.0, 300.0, 2.4e-12, 2.2e-12, 0.50e-12};

struct TriodeEval {
    double ip{0.0};
    double gm{0.0};
    double go{0.0};
};

inline TriodeEval evalKorenTriode(double vpk, double vgk, const KorenTriodeParams& tp) noexcept {
    if (vpk <= 0.0) {
        return {0.0, 0.0, 0.0};
    }
    const double rad = std::sqrt(tp.kvb + vpk * vpk);
    const double x = tp.kp * (1.0 / tp.mu + vgk / rad);
    double sp = 0.0;
    double dspDx = 0.0;
    if (x > 35.0) {
        sp = x;
        dspDx = 1.0;
    } else if (x < -35.0) {
        sp = std::exp(-35.0);
        dspDx = 0.0;
    } else {
        const double ex = std::exp(x);
        sp = std::log1p(ex);
        dspDx = ex / (1.0 + ex);
    }
    const double e1 = (vpk / tp.kp) * sp;
    if (e1 <= 0.0) {
        return {0.0, 0.0, 0.0};
    }
    const double ePow = std::pow(e1, tp.ex);
    const double ip = 2.0 * ePow / tp.kg1;
    const double dipDe1 = 2.0 * tp.ex * (ePow / e1) / tp.kg1;

    const double dxDvg = tp.kp / rad;
    const double dxDvp = -tp.kp * vgk * vpk / (rad * rad * rad);
    const double de1Dvg = (vpk / tp.kp) * dspDx * dxDvg;
    const double de1Dvp = (sp / tp.kp) + (vpk / tp.kp) * dspDx * dxDvp;

    return {ip, dipDe1 * de1Dvg, dipDe1 * de1Dvp};
}

struct KorenPentodeParams {
    double mu;
    double ex;
    double kg1;
    double kg2;
    double kp;
    double kvb;
    double va;
    double ccg;
    double cgp;
    double ccp;
};

inline constexpr KorenPentodeParams kTube6BM8P{9.5, 1.35, 565.0, 1620.0, 50.0, 24.0, 1000.0, 9.0e-12, 0.5e-12, 6.5e-12};
inline constexpr KorenPentodeParams kTube7189{19.5, 1.35, 438.0, 2280.0, 60.0, 24.0, 1800.0, 10.8e-12, 0.5e-12, 6.5e-12};

struct PentodeEval {
    double ip{0.0};
    double ig2{0.0};
    double gm{0.0};
    double go{0.0};
    double gmG2{0.0};
    double g2G1{0.0};
    double g2G2{0.0};
};

inline PentodeEval evalKorenPentode(double vpk, double vg2k, double vg1k, const KorenPentodeParams& tp) noexcept {
    const double vg2 = std::max(vg2k, 1.0);
    const double x = tp.kp * (1.0 / tp.mu + vg1k / vg2);
    double sp = 0.0;
    double dspDx = 0.0;
    if (x > 35.0) {
        sp = x;
        dspDx = 1.0;
    } else if (x < -35.0) {
        sp = std::exp(-35.0);
        dspDx = 0.0;
    } else {
        const double ex = std::exp(x);
        sp = std::log1p(ex);
        dspDx = ex / (1.0 + ex);
    }
    const double e1 = (vg2 / tp.kp) * sp;
    if (e1 <= 0.0) {
        return {};
    }
    const double ePow = std::pow(e1, tp.ex);
    const double dePowDe1 = tp.ex * (ePow / e1);

    const double dxDg1 = tp.kp / vg2;
    const double dxDg2 = (vg2k > 1.0) ? (-tp.kp * vg1k / (vg2 * vg2)) : 0.0;
    const double de1Dg1 = (vg2 / tp.kp) * dspDx * dxDg1;
    const double de1Dg2 = (vg2k > 1.0) ? (sp / tp.kp + (vg2 / tp.kp) * dspDx * dxDg2) : 0.0;

    const double dePowDg1 = dePowDe1 * de1Dg1;
    const double dePowDg2 = dePowDe1 * de1Dg2;

    PentodeEval out;
    out.ig2 = ePow / tp.kg2;
    out.g2G1 = dePowDg1 / tp.kg2;
    out.g2G2 = dePowDg2 / tp.kg2;

    if (vpk > 0.0) {
        const double u = vpk / tp.kvb;
        const double at = std::atan(u);
        const double datDvp = 1.0 / (tp.kvb * (1.0 + u * u));
        const double vaFac = 1.0 + vpk / tp.va;
        const double pShape = at * vaFac;
        const double dpShapeDvp = datDvp * vaFac + at / tp.va;

        out.ip = (ePow / tp.kg1) * pShape;
        out.gm = (dePowDg1 / tp.kg1) * pShape;
        out.gmG2 = (dePowDg2 / tp.kg1) * pShape;
        out.go = (ePow / tp.kg1) * dpShapeDvp;
    }
    return out;
}

} // namespace et5m::dsp
