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
 * Stage 3 Lower Manual + Stage 5 OA91x4 Tremolo + 50K Manual Balance + 2SB170A Mixer Amp.
 *
 * - 44 Lower keys (C2..G5, MIDI 36..79) with dynamic N-key 5.905 kOhm chord loading on l_bus.
 * - 8 Lower stop combinations (CELLO, HORN, DIAPASON) + 2SB170A CE Lower Preamp.
 * - Coupled OA91x4 balanced diode-bridge Tremolo (55 H / 1.2 kOhm LFO xformer) on Upper collector.
 * - Floating-bridge 50K MANUAL BALANCE + 0.01 uF variable pole + 2SB170A Mixer Amp.
 */
class LowerManualAndMixer {
public:
    static constexpr int kFirstMidi = 36; // C2
    static constexpr int kNumKeys = 44;   // C2 .. G5 (MIDI 36..79)

    enum StopBit : uint8_t {
        kCelloBit    = 1u << 0,
        kHornBit     = 1u << 1,
        kDiapasonBit = 1u << 2,
    };

    LowerManualAndMixer();

    void prepare(double sampleRateOs,
                 double rMixLoadOhms = 100000.0,
                 double alphaLower = 0.50,
                 double alphaMixer = 0.50,
                 bool hardwareVoicingBalance = false) noexcept;
    void reset() noexcept;

    void setStops(bool cello, bool horn, bool diapason) noexcept;
    void setStopMask(uint8_t mask) noexcept;
    void setManualBalance(double bal01) noexcept; // 0.0 = Lower max, 1.0 = Upper max
    void setTremoloEnabled(bool enabled) noexcept;

    void setKeyState(int midiNote, bool isDown) noexcept;
    void releaseAllKeys() noexcept;
    [[nodiscard]] int getActiveKeyCount() const noexcept { return activeKeyCount_; }

    /** Process one oversampled tick from ToneGenerator (Lower) + Upper V_oc + LFO vib_w. */
    [[nodiscard]] double processSample(const ToneGenerator& tg, double upperVoc, double vibLfoVolts) noexcept;

    /** Process directly from Lower l_bus input voltage + Upper V_oc + LFO voltage (for Stage 3 AC tests). */
    [[nodiscard]] double processBusInputs(double lowerBusDriveVolts,
                                          int forcedNumKeys,
                                          double upperVoc,
                                          double vibLfoVolts) noexcept;

    /** Standalone Stage 5 OA91x4 Tremolo bridge test matching stage5_tremolo_bridge.cir (25k/25k || 0.01u || 6k). */
    static void runStandaloneTremoloSample(double& xT0,
                                           double& xT1,
                                           double& xT2,
                                           double& vC15Prev,
                                           double& vOutPrev,
                                           double& vTb,
                                           double& vLr,
                                           double uPre,
                                           double uLfo,
                                           bool bypassSw,
                                           double sampleRate,
                                           double& outV) noexcept;

private:
    using LowerFilterMna = CompanionMna<18, 8, 2, 0, 1, 1>;

    void buildLowerStopFilters() noexcept;
    void buildSingleLowerFilter(uint8_t mask, LowerFilterMna& mna) const noexcept;
    void updateLowerChordLoading(int nKeys) noexcept;
    void rebuildMixerMatrix() noexcept;
    [[nodiscard]] double processLowerFilter(double lBusDriveVolts, int nKeys) noexcept;
    [[nodiscard]] double processMixerAndTremolo(double lowerVoc, double upperVoc, double vibLfoVolts) noexcept;

    double sampleRateOs_{96000.0};
    double rMixLoadOhms_{100000.0};
    double alphaLower_{0.50};
    double alphaMixer_{0.50};
    bool hardwareVoicingBalance_{false};

    std::array<bool, kNumKeys> keyDown_{};
    int activeKeyCount_{0};
    int appliedKeyCount_{1};

    // 8 Lower stop combinations
    std::vector<LowerFilterMna> lowerFilters_;
    uint8_t activeMask_{kDiapasonBit};
    uint8_t targetMask_{kDiapasonBit};
    uint8_t prevMask_{kDiapasonBit};
    int xfadeRemaining_{0};
    int xfadeTotal_{480};

    // Controls for Tremolo & Balance
    double balance_{0.50};
    double appliedBalance_{0.50};
    bool tremoloEnabled_{false};
    double tremoloMix_{0.0}; // Smoothly ramped 0 (bypass) .. 1 (active bridge)

    // LFO 55 H transformer Backward-Euler state (3x3)
    Mat<3, 3> cLfoDt_{};
    Mat<3, 3> mLfoInv_{};
    double rLr_{0.0};
    Vec<3> xLfo_{};

    // Coupled Tremolo + Manual Balance + Mixer Amp (16-node Backward-Euler)
    struct SparseEntry {
        uint8_t row{0};
        uint8_t col{0};
        double val{0.0};
    };
    static constexpr int kMixNodes = 16;
    Mat<kMixNodes, kMixNodes> cMixDt_{};
    Mat<kMixNodes, kMixNodes> mMixInv_{};
    std::array<SparseEntry, 64> cMixDtNz_{};
    std::size_t numCmixDtNz_{0};
    std::array<uint8_t, kMixNodes> activeMixRhs_{};
    std::size_t numActiveMixRhs_{0};
    double rTb_{0.0};
    Vec<kMixNodes> kVecTb_{};
    Vec<kMixNodes> xMix_{};
    double vTb_{0.0};
    double vLr_{0.0};
};

} // namespace et5m::dsp
