#pragma once

#include "et5m/LowerManualAndMixer.hpp"
#include "et5m/MidiRouter.hpp"
#include "et5m/Oversampler.hpp"
#include "et5m/PedalManual.hpp"
#include "et5m/SpringReverb.hpp"
#include "et5m/ToneGenerator.hpp"
#include "et5m/TubeMainAmp.hpp"
#include "et5m/UpperManual.hpp"
#include "et5m/VibratoLfo.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace et5m::dsp {

inline constexpr double kRefA4Hz = 440.0;
inline constexpr double kUpperSustainNominalTauMs = 450.0;
inline constexpr std::size_t NUM_STOPS = 10;

struct EngineState {
    // [0..4]: Upper (Diapason, Flute, Violin, Oboe, Trumpet)
    // [5..7]: Lower (Diapason, Cello, Horn)
    // [8..9]: Pedal (Bourdon, Trombone)
    std::array<bool, NUM_STOPS> activeStops{
        false, true, false, false, false,
        true,  false, false,
        true,  false
    };

    bool tremoloOn{false};
    bool vibratoOn{false};
    bool pedalSustain{false};
    bool upperSustain{false};
    bool kneeSustain{false};

    double hallTone{0.0};
    double pedalVolume{0.85};
    double manualBalance{0.50};
    double repeatSpeed{0.50};     // VIB. TRE. SPEED [0..1]
    double sustainTimeMs{650.0};  // SUSTAIN TIME [80..900 ms] -> wiper [0.05..0.99]
    double expression{1.0};       // Expression pedal [0..1]
    double masterVolume{0.85};    // Master output [0..1]
    double cabinetMix{0.0};       // Reserved for future Stage 6 cabinet integration [0..1]
    double tubeDrive{1.0};        // Reserved for future TubeMainAmp integration [0.25..2.0]

    bool tubeAmpBypass{true};     // Direct line output until TubeMainAmp/Cabinet measurements are ready
    bool authentic13Tuning{true};
    double a4Hz{kRefA4Hz};
};

/**
 * Integrated Pure C++20 ET-5M Organ Physical Circuit Engine.
 *
 * Runs Stages 1-5 at oversampled rate fs_os (2x host rate when host < 88.2 kHz),
 * with zero JUCE dependencies and zero heap allocations in the audio thread.
 */
class ET5MEngine {
public:
    void prepare(double hostSampleRate) noexcept;
    void reset() noexcept;

    void setState(const EngineState& state) noexcept;
    [[nodiscard]] const EngineState& getState() const noexcept { return state_; }

    void noteOn(ManualTarget manual, int midiNote) noexcept;
    void noteOff(ManualTarget manual, int midiNote) noexcept;
    void allNotesOff() noexcept;

    /** Process one host-rate mono sample (returned normalized around [-1, +1]). */
    [[nodiscard]] double processSample() noexcept;

    /** Process a host-rate mono/stereo block cleanly. */
    void processBlock(float* left, float* right, int numSamples) noexcept;

    /** Query active key bitmasks for UI keyboard synchronization. */
    [[nodiscard]] bool isKeyActive(ManualTarget manual, int midiNote) const noexcept;

    /** Future Stage 6 speaker/cabinet identification hook (currently unity transparent). */
    [[nodiscard]] double processCabinetHook(double spkSample) const noexcept { return spkSample; }

    [[nodiscard]] double getOversampledRate() const noexcept { return sampleRateOs_; }
    [[nodiscard]] double getLastRmsLevel() const noexcept { return lastRms_; }

private:
    [[nodiscard]] double stepOversampledCore() noexcept;

    double hostSampleRate_{48000.0};
    double sampleRateOs_{96000.0};
    int osFactor_{2};
    EngineState state_{};

    ToneGenerator toneGen_{};
    VibratoLfo vibratoLfo_{};
    UpperManual upper_{};
    LowerManualAndMixer lowerAndMixer_{};
    PedalManual pedal_{};
    SpringReverb reverb_{};
    TubeMainAmp mainAmp_{};

    HalfBand2xFilter pedalUpsampler_{};
    HalfBand2xFilter outputDecimator_{};
    double pedalOsPrev_{0.0};
    double pedalOsCurr_{0.0};
    int pedalTickPhase_{0};

    // Active key masks (reference counted in plugin layer or direct boolean state here)
    std::array<uint8_t, UpperManual::kNumKeys> upperCounts_{};
    std::array<uint8_t, LowerManualAndMixer::kNumKeys> lowerCounts_{};
    std::array<uint8_t, PedalManual::kNumKeys> pedalCounts_{};

    double acHpfB0_{1.0};
    double acHpfB1_{-1.0};
    double acHpfA1_{0.0};
    double acHpf1X1_{0.0};
    double acHpf1Y1_{0.0};
    double acHpf2X1_{0.0};
    double acHpf2Y1_{0.0};

    double smoothedMasterVol_{0.85};
    double masterSmoothAlpha_{0.001};

    double lastRms_{0.0};
};

} // namespace et5m::dsp
