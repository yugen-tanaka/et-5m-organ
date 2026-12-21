#pragma once

#include "et5m/LinearAlgebra.hpp"
#include "et5m/SemiconductorModels.hpp"
#include "et5m/SpiceTables.hpp"
#include "et5m/ToneGenerator.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace et5m::dsp {

/**
 * Stage 2 Upper Manual:
 * - 44 keys (F2..C6, MIDI 41..84) grouped into SEAT 1..5 (Cin = Cout in {0.01..0.10 uF})
 * - Shared 44-key bias bus (V_bias ~ -0.307 V) + saturated-BJT exponential VCA
 * - Coupled 5 kOhm / 300 Ohm SUSTAIN TIME bus with OA91 diode KCL & 30 uF keyer ODE
 * - 32 stop combinations of coupled R.MIX + 5 Upper Tone Filters + Common-Base 2SB170 Preamp
 */
class UpperManual {
public:
    static constexpr int kFirstMidi = 41; // F2
    static constexpr int kNumKeys = 44;   // F2 .. C6 (MIDI 41..84)
    static constexpr int kNumSeats = 5;
    static constexpr std::size_t kLutSize = 241; // vcap in [-12.0, 0.0] step 0.05 V

    enum StopBit : uint8_t {
        kViolinBit   = 1u << 0,
        kDiapasonBit = 1u << 1,
        kOboeBit     = 1u << 2,
        kTrumpetBit  = 1u << 3,
        kFluteBit    = 1u << 4,
    };

    UpperManual();

    void prepare(double sampleRateOs,
                 bool coupledChassisMode = true,
                 double r3kTrimmerOhms = 1500.0,
                 double acGainScale = 1.0,
                 bool hardwareVoicingBalance = false) noexcept;
    void reset() noexcept;

    void setStops(bool violin, bool diapason, bool oboe, bool trumpet, bool flute) noexcept;
    void setStopMask(uint8_t mask) noexcept;
    void setSustain(bool sustainOn, double wiper) noexcept;
    void setKeyState(int midiNote, bool isDown) noexcept;
    void releaseAllKeys() noexcept;

    /** Process one oversampled (e.g. 96 kHz) sample using Stage 1 ToneGenerator outputs. */
    [[nodiscard]] double processSample(const ToneGenerator& tg) noexcept;

    /** Process one oversampled sample directly from 5 per-seat voltage inputs (for AC/unit tests). */
    [[nodiscard]] double processSeatInputs(const std::array<double, kNumSeats>& seatVolts) noexcept;

    /** Query keyer state for diagnostics/unit tests. */
    [[nodiscard]] double getKeyVcap(int keyIdx) const noexcept;
    [[nodiscard]] double getVbias() const noexcept { return vBias_; }
    [[nodiscard]] double getKeyerGainAtVcap(double vcap) const noexcept;
    [[nodiscard]] double getKeyerVcAtVcap(double vcap) const noexcept;
    [[nodiscard]] uint8_t getStopMask() const noexcept { return targetMask_; }

    /** Return seat index [0..4] for key index [0..43]. */
    [[nodiscard]] static constexpr int keyToSeat(int keyIdx) noexcept {
        if (keyIdx < 9) return 0;
        if (keyIdx < 18) return 1;
        if (keyIdx < 27) return 2;
        if (keyIdx < 36) return 3;
        return 4;
    }

private:
    using FilterMna = CompanionMna<35, 17, 2, 0, 5, 1>;

    void buildKeyerLuts() noexcept;
    void buildAllStopFilters() noexcept;
    void buildSingleStopFilter(uint8_t mask, FilterMna& mna) const noexcept;
    void stepSustainControlBlock() noexcept;

    [[nodiscard]] static double solveKeyerOp(double vcap, double vbias, double& outVbExt, double& outIb) noexcept;
    [[nodiscard]] static double computeKeyerAcGain(double vcap, double vbias) noexcept;
    [[nodiscard]] double interpLut(const std::array<double, kLutSize>& lut, double vcap) const noexcept;

    double sampleRateOs_{96000.0};
    bool coupledChassisMode_{true};
    double r3kTrimmerOhms_{1500.0};
    double acGainScale_{1.0};
    bool hardwareVoicingBalance_{false};
    double vcapEq_{0.0};
    double vcRest_{0.0};

    // Sustain & keyer state
    bool sustainOn_{false};
    double wiper_{0.80};
    double vBias_{-0.3072};
    std::array<bool, kNumKeys> keyDown_{};
    std::array<double, kNumKeys> vcap_{};
    std::array<double, kNumKeys> vcPrev_{};
    std::array<double, kNumKeys> vcCurr_{};
    std::array<double, kNumKeys> gcolPrev_{};
    std::array<double, kNumKeys> gcolCurr_{};

    // Per-key 250 kOhm + Cin[seat] input 1-pole bilinear HPF state
    std::array<double, kNumSeats> hpfB0_{};
    std::array<double, kNumSeats> hpfB1_{};
    std::array<double, kNumSeats> hpfA1_{};
    std::array<double, kNumKeys> hpfX1_{};
    std::array<double, kNumKeys> hpfY1_{};

    int ctrlBlockSize_{24};
    int ctrlCounter_{0};

    // Precomputed LUTs over vcap in [-12.0, 0.0]
    std::array<double, kLutSize> vcLut_{};
    std::array<double, kLutSize> gcolLut_{};

    // 32 stop-combination MNA networks + click-free crossfade
    std::vector<FilterMna> filters_;
    uint8_t activeMask_{0x02}; // DIAPASON default
    uint8_t targetMask_{0x02};
    uint8_t prevMask_{0x02};
    int xfadeSamplesRemaining_{0};
    int xfadeTotalSamples_{480};
};

} // namespace et5m::dsp
