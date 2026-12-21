#pragma once

#include "et5m/LinearAlgebra.hpp"
#include "et5m/SemiconductorModels.hpp"
#include "et5m/SpiceTables.hpp"
#include "et5m/ToneGenerator.hpp"

#include <array>
#include <cstdint>

namespace et5m::dsp {

/**
 * Stage 4 Pedal Manual:
 * - 13 Pedal keys (C2..C3, MIDI 36..48) with 100 kOhm Fundamental + 500 kOhm Quint (-13.979 dB)
 * - 13-channel coupled Pedal Sustain + Shared Emitter-Bus Voice-Ducking ODE (C3=3uF, C10=10uF, OA91, Q_ks)
 * - 16-node post-keyer Backward-Euler MNA (0.04 uF Miller integrator, BOURDON, TROMBONE, 50k+5k PEDAL VR)
 *   coupled to 3-port analytical Gummel-Poon Q_ped Newton solver.
 */
class PedalManual {
public:
    static constexpr int kFirstMidi = 36; // C2
    static constexpr int kNumKeys = 13;   // C2 .. C3 (MIDI 36..48)

    enum StopBit : uint8_t {
        kBourdonBit  = 1u << 0,
        kTromboneBit = 1u << 1,
    };

    void prepare(double sampleRatePedal,
                 double rOutLoadOhms = 250000.0,
                 bool suppressCommonModeThump = false) noexcept;
    void reset() noexcept;

    void setStops(bool bourdon, bool trombone) noexcept;
    void setStopMask(uint8_t mask) noexcept;
    void setSustain(bool sustainOn, double wVr = 0.35) noexcept;
    void setVolume(double vol01) noexcept;

    void setKeyState(int midiNote, bool isDown) noexcept;
    void releaseAllKeys() noexcept;

    /** Process one sample at sampleRatePedal using ToneGenerator. */
    [[nodiscard]] double processSample(const ToneGenerator& tg) noexcept;

    /** Process one sample with explicit Fund + Quint input on key 0 (for Stage 4 SPICE-vs-DSP tests). */
    [[nodiscard]] double processTestDrive(double fundVolts, double quintVolts, bool key0Down = true) noexcept;

    [[nodiscard]] double getKeyVcap(int keyIdx) const noexcept;
    [[nodiscard]] double getKeVoltage() const noexcept { return ke_; }
    [[nodiscard]] double getPsPedVoltage() const noexcept { return psPed_; }

private:
    static constexpr int kPkNodes = 16;

    void rebuildPostKeyerMatrix() noexcept;
    void solvePostKeyerDcInit() noexcept;
    void solveQksAtVth(double vTh, double pColVal, double& veb, double& vcb,
                       double& outVbExt, double& outIc, double& outIe) const noexcept;
    void solveQksChannel(int ch, double vqMixTh, double pColVal, double& outVbExt, double& outIc, double& outIe) noexcept;
    void solveQped3Port(const Vec<3>& xOc3, Vec<3>& x3, Vec<3>& outI3) const noexcept;
    [[nodiscard]] double stepCoupledPedal(const std::array<double, kNumKeys>& uTh) noexcept;

    double sampleRate_{48000.0};
    double rOutLoadOhms_{250000.0};
    bool suppressCommonModeThump_{false};

    uint8_t stopMask_{kBourdonBit};
    uint8_t appliedStopMask_{kBourdonBit};
    bool sustainOn_{false};
    double wVr_{0.35};
    double vol_{0.85};
    double appliedVol_{0.85};

    std::array<bool, kNumKeys> keyDown_{};
    std::array<double, kNumKeys> vcap_{};
    std::array<double, kNumKeys> vc3u_{};
    std::array<double, kNumKeys> qksVeb_{};
    std::array<double, kNumKeys> qksVcb_{};

    double ke_{-1.16321};
    double veBus_{-1.16321};
    double psPed_{-10.9229};

    struct SparseEntry {
        uint8_t row{0};
        uint8_t col{0};
        double val{0.0};
    };

    // 16-node post-keyer Backward-Euler MNA
    Mat<kPkNodes, kPkNodes> gPk_{};
    Mat<kPkNodes, kPkNodes> cPkDt_{};
    Mat<kPkNodes, kPkNodes> mPkInv_{};
    std::array<SparseEntry, 96> cPkDtNz_{};
    std::size_t numCpkDtNz_{0};
    std::array<uint8_t, kPkNodes> activePkRhsRows_{};
    std::size_t numActivePkRhs_{0};
    Mat<3, 3> z3_{};
    Vec<kPkNodes> xPk_{};
};

} // namespace et5m::dsp
