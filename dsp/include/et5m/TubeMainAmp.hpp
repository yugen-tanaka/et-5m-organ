#pragma once

#include "et5m/LinearAlgebra.hpp"
#include "et5m/SemiconductorModels.hpp"
#include "et5m/SpiceTables.hpp"

#include <array>
#include <cstdint>

namespace et5m::dsp {

/**
 * Stage 5 Part 3: Tube Main Amplifier
 * (12AX7 T1 -> CdS Optical Expression -> 12AX7 T2 -> 6AV6 Cathodyne PI ->
 *  Dual 7189 Push-Pull + Positive Grid Conduction -> 8K:4R Coupled OT -> 10K/100R Global NFB).
 *
 * Runs exact 26-variable Backward-Euler MNA at fs_os (e.g. 96 kHz) with:
 * - Analytical 11-port / 9-branch Koren Newton solver (warm-started, backtracking line search)
 * - Exact O(N^2) Sherman-Morrison rank-1 updates for CdS Expression R_cds(t) and NFB switch
 * - Exact DC operating-point initialization (zero startup transient)
 */
class TubeMainAmp {
public:
    void prepare(double sampleRateOs, double initialRCdsOhms = 20000.0, bool nfbOpen = false) noexcept;
    void reset() noexcept;

    /** Set Expression pedal [0.0..1.0] (with asymmetric 25ms/65ms CdS optical lag) or direct R_cds. */
    void setExpressionNormalized(double expr01) noexcept;
    void setDirectRCdsOhms(double rCdsOhms, bool immediate = false) noexcept;
    void setNfbOpen(bool nfbOpen) noexcept;

    /** Process one oversampled tick; input is voltage at in_node (V), returns v(spk_out) (V). */
    [[nodiscard]] double processSample(double vIn) noexcept;
    void stepExpressionLagOnly() noexcept;

    [[nodiscard]] double getCurrentRCdsOhms() const noexcept { return 1.0 / gCdsApplied_; }
    [[nodiscard]] double getSpeakerVoltage() const noexcept { return x_[22]; }

private:
    static constexpr int kNumVars = 26;
    static constexpr int kNumPorts = 11;
    static constexpr int kNumBranches = 9;

    void buildMatrices() noexcept;
    void refreshPortImpedance() noexcept;
    void solveDcInit() noexcept;
    static void evalBranchCurrentsOnly(const Vec<kNumPorts>& v, Vec<kNumBranches>& outI) noexcept;
    static void evalBranchCurrentsAndJac(const Vec<kNumPorts>& v,
                                         Vec<kNumBranches>& outI,
                                         Mat<kNumBranches, kNumPorts>& outJ) noexcept;
    void solveNewtonPorts(const Vec<kNumPorts>& vOc, Vec<kNumPorts>& v, Vec<kNumBranches>& outI) const noexcept;

    double sampleRateOs_{96000.0};
    double gCdsTarget_{1.0 / 20000.0};
    double gCdsCurrent_{1.0 / 20000.0};
    double gCdsApplied_{1.0 / 20000.0};
    bool directCdsMode_{false};
    bool nfbOpen_{false};
    bool nfbOpenApplied_{false};
    int cdsUpdateCounter_{0};

    struct SparseEntry {
        uint8_t row{0};
        uint8_t col{0};
        double val{0.0};
    };

    Mat<kNumVars, kNumVars> gMat_{};
    Mat<kNumVars, kNumVars> cDt_{};
    Mat<kNumVars, kNumVars> mInv_{};
    Mat<kNumVars, kNumBranches> mInvP_{};
    Mat<kNumPorts, kNumBranches> zPorts_{};
    std::array<SparseEntry, 128> cDtNz_{};
    std::size_t numCdtNz_{0};
    std::array<uint8_t, kNumVars> activeRhsRows_{};
    std::size_t numActiveRhs_{0};
    std::array<uint8_t, kNumVars> activeOutRows_{};
    std::size_t numActiveOut_{0};
    Vec<kNumVars> xOcBias_{};
    Vec<kNumVars> x_{};
    Vec<kNumPorts> vPorts_{};
    Vec<kNumPorts> vPrevPorts_{};
};

} // namespace et5m::dsp
