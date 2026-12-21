#pragma once

#include <array>

namespace et5m::dsp {

/**
 * Zero-allocation 2x polyphase half-band IIR allpass decimator / upsampler (HIIR topology).
 * Uses 3 + 3 parallel allpass branches (13th-order exact EMQF elliptic half-band),
 * providing -94.85 dB stopband attenuation above 0.58 * fs_host and 1.4e-9 dB passband ripple
 * up to 0.42 * fs_host.
 */
class HalfBand2xFilter {
public:
    void reset() noexcept {
        zA_.fill(0.0);
        zB_.fill(0.0);
    }

    /** Decimate two consecutive 2x-oversampled samples (x0, x1) into one host-rate sample. */
    [[nodiscard]] double processDecimate(double x0, double x1) noexcept {
        const double yA = processAllpass(x1, kCoeffsA, zA_);
        const double yB = processAllpass(x0, kCoeffsB, zB_);
        return 0.5 * (yA + yB);
    }

    /** Upsample one host-rate sample x into two 2x-oversampled samples (y0, y1) at unity DC gain. */
    void processUpsample(double x, double& y0, double& y1) noexcept {
        y0 = processAllpass(x, kCoeffsB, zB_);
        y1 = processAllpass(x, kCoeffsA, zA_);
    }

private:
    static constexpr std::array<double, 3> kCoeffsA = {
        0.0453621641615128,
        0.3371496869672301,
        0.7080641354208695,
    };

    static constexpr std::array<double, 3> kCoeffsB = {
        0.1680874806166902,
        0.5223778531608451,
        0.8974455907732889,
    };

    static double processAllpass(double x, const std::array<double, 3>& coeffs, std::array<double, 3>& z) noexcept {
        double v = x;
        for (std::size_t i = 0; i < 3; ++i) {
            const double a = coeffs[i];
            const double y = a * v + z[i];
            z[i] = v - a * y;
            v = y;
        }
        return v;
    }

    std::array<double, 3> zA_{};
    std::array<double, 3> zB_{};
};

} // namespace et5m::dsp
