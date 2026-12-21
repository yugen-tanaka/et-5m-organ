#pragma once

#include "et5m/LinearAlgebra.hpp"
#include "et5m/SemiconductorModels.hpp"

#include <array>

namespace et5m::dsp {

/**
 * Stage 5 Part 1: 2SB135 Phase-Shift Vibrato LFO + 2SB170A Emitter-Follower Buffer (Q_buf -> c_osc).
 *
 * Runs exact 16-node Backward-Euler MNA at 2000 Hz with analytical 6-node Gummel-Poon Newton
 * solver and Sherman-Morrison rank-1 updates for continuous 50K VR speed control (7.77..12.88 Hz).
 */
class VibratoLfo {
public:
    static constexpr double kLfoRateHz = 2000.0;
    static constexpr double kHartleyFmCentsPerVolt = 15.292323702 / 2.30; // From stage1_hartley_master.cir

    void prepare(double sampleRateOs, double rateScale = 1.0) noexcept;
    void reset() noexcept;

    /** Set speed in [0.0, 1.0] (0 = 50 kOhm -> 7.77 Hz, 1 = 0 kOhm -> 12.88 Hz) or direct R_vr in Ohms. */
    void setSpeedNormalized(double speed01) noexcept;
    void setSpeedResistorOhms(double rVrOhms) noexcept;

    /** Advance by one oversampled audio tick and return (vib_w voltage V, Hartley FM cents if vibratoOn). */
    void processSample(bool vibratoOn, double& outVibVolts, double& outFmCents) noexcept;

    /** Step LFO directly by one 2000 Hz tick (for unit tests against stage5_vibrato_osc.cir). */
    [[nodiscard]] double stepLfoTick(double tSec) noexcept;
    [[nodiscard]] double getCurrentCosc() const noexcept { return x_[kNodeVc]; }
    [[nodiscard]] double getCurrentVibW() const noexcept { return x_[kNodeVw]; }

private:
    static constexpr int kNodeVr = 0;
    static constexpr int kNodeVc = 1;
    static constexpr int kNodeN1 = 2;
    static constexpr int kNodeN2 = 3;
    static constexpr int kNodeVb = 4;
    static constexpr int kNodeVe = 5;
    static constexpr int kNodeEb = 6;
    static constexpr int kNodeNpot = 7;
    static constexpr int kNodeVw = 8;
    static constexpr int kNodeNtre = 9;
    static constexpr int kNodeCoi = 10;
    static constexpr int kNodeBoi = 11;
    static constexpr int kNodeEoi = 12;
    static constexpr int kNodeCbi = 13;
    static constexpr int kNodeBbi = 14;
    static constexpr int kNodeEbi = 15;

    void buildMatrices() noexcept;
    void solveDcInit() noexcept;
    static void solveGp6(const Mat<6, 6>& z6, const Vec<6>& xOc6, Vec<6>& x6, Vec<6>& outCur) noexcept;

    double sampleRateOs_{96000.0};
    double rateScale_{1.0};
    double lfoPhase_{0.0};
    double rVrOhms_{25000.0};
    double gP1Current_{1.0 / 35000.0};

    Mat<16, 16> cMat_{};
    Mat<16, 16> cDt_{};
    Mat<16, 16> mInv_{};
    Mat<6, 6> z6_{};
    Vec<16> x_{};

    double vwPrev_{0.0};
    double vwCurr_{0.0};
    double tickTimeSec_{0.0};
};

} // namespace et5m::dsp
