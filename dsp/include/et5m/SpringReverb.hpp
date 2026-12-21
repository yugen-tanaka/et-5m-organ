#pragma once

#include "et5m/LinearAlgebra.hpp"
#include "et5m/SpiceTables.hpp"

#include <array>
#include <vector>

namespace et5m::dsp {

/**
 * Stage 5 Part 4: 6BM8 (ECL82) Spring Reverb Driver & HALL TONE Mix.
 *
 * - Exact SPICE-verified 6BM8 triode + pentode + 12 H : 12 mH (k=0.99, R_p=180 ohm)
 *   driver transformer CompanionMna + 100 kOhm dry / HALL TONE 50K VR wet network.
 * - Dispersive mechanical spring tank model (4 cascaded allpass dispersion stages +
 *   4 parallel 3.8 kHz lowpass-damped feedback delay lines), explicitly separated from
 *   the SPICE-verified electrical driver.
 */
class SpringReverb {
public:
    static constexpr std::size_t kMaxDelaySamples = 16384;

    SpringReverb();

    void prepare(double sampleRateOs, bool standaloneSpiceTestMode = false) noexcept;
    void reset() noexcept;

    void setHallTone(double hall01) noexcept;

    /** Process one oversampled tick; returns sum voltage feeding Main Amp input. */
    [[nodiscard]] double processSample(double vIn) noexcept;

private:
    // Driver MNA: 6BM8 triode + pentode + 12H:12mH xformer -> rev_drv (8 ohm load)
    // Nodes: 0:vin, 1:g6t, 2:k6t, 3:p6t, 4:g16p, 5:k6p, 6:p6p, 7:brev, 8:p6pw, 9:rev_drv
    using DriverMna = CompanionMna<10, 5, 0, 1, 1, 1>;

    // Standalone SPICE AC check MNA for HALL TONE 50K VR + 100K dry / 1K wet -> g_next
    // Nodes: 0:vin, 1:g6t, 2:k6t, 3:p6t, 4:g16p, 5:k6p, 6:p6p, 7:brev, 8:p6pw, 9:rev_drv,
    //        10:hall_w, 11:sum_n, 12:g_next
    // Wait: standalone test can use DriverMna output rev_drv -> algebraic hall_w -> 2nd tiny MNA for sum_n -> g_next!
    using SumMna = CompanionMna<3, 1, 0, 0, 2, 1>; // 0:hall_w, 1:sum_n, 2:g_next

    void buildDriverMna() noexcept;
    void buildSumMna() noexcept;
    void configureTankDelays() noexcept;
    [[nodiscard]] double processTank(double vRevDrv) noexcept;

    double sampleRateOs_{96000.0};
    bool standaloneSpiceTestMode_{false};
    double hallTone_{0.0};
    double smoothedHallTone_{0.0};
    double hallSmoothAlpha_{0.001};
    double appliedHallTone_{0.0};

    DriverMna driverMna_{};
    SumMna sumMna_{};

    // 4 cascaded allpass dispersion stages
    std::vector<double> apBuf_; // 4 * kMaxDelaySamples
    std::array<int, 4> apDelays_{};
    std::array<int, 4> apPos_{};

    // 4 parallel damped feedback delay lines
    std::vector<double> fbBuf_; // 4 * kMaxDelaySamples
    std::array<int, 4> fbDelays_{};
    std::array<int, 4> fbPos_{};
    std::array<double, 4> fbLpState_{};
    std::array<double, 4> fbPrevDelayOut_{};
    double lpB0_{0.2};
    double lpB1_{0.2};
    double lpA1_{0.6};
};

} // namespace et5m::dsp
