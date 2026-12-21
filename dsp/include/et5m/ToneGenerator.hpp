#pragma once

#include "et5m/SpiceTables.hpp"

#include <array>
#include <cstddef>
#include <vector>

namespace et5m::dsp {

/**
 * Stage 1 Power Supply (-12V) & 67-Transistor Hartley + Blocking-Divider Tone Generator.
 *
 * Manages 49 continuous pitches (MIDI 36 C2 .. MIDI 84 C6) derived from 6 Hartley master
 * oscillators (D7, E7, F#7, G#7, A#7, C8) and 1/2 + 1/3 blocking-oscillator divider cascades.
 * Each pitch wavetable is synthesized from the SPICE-verified 3-phase base relaxation ODE
 * and analytical continuous-time RC output high-pass network, bandlimited to < 0.45 * fs_os.
 */
class ToneGenerator {
public:
    static constexpr int kMinMidi = 36; // C2
    static constexpr int kMaxMidi = 84; // C6
    static constexpr int kNumPitches = kMaxMidi - kMinMidi + 1; // 49
    static constexpr std::size_t kTableSize = 1024;

    ToneGenerator();

    void prepare(double sampleRateOs) noexcept;
    void resetPhases() noexcept;

    void setTuning(double a4Hz, bool authentic13Tuning) noexcept;

    /** Advance all 49 free-running oscillator phases by 1 sample at fs_os with optional FM in cents. */
    void advanceAll(double vibratoCents) noexcept;

    /** Read cubic-interpolated Stage 1 open-circuit output voltage (V) for MIDI note [36..84]. */
    [[nodiscard]] double samplePitch(int midiNote) const noexcept;

    /** Query nominal pitch frequency (Hz) for MIDI note [36..84]. */
    [[nodiscard]] double getPitchHz(int midiNote) const noexcept;

    /** Map MIDI note [36..84] to verified Stage 1 divider parameter index [0..10]. */
    [[nodiscard]] static int midiToStageIndex(int midiNote) noexcept;

    /** Returns true if MIDI note belongs to a 1/3 divider chain (C#, D#, F, G, A, B). */
    [[nodiscard]] static bool isThirdChainNote(int midiNote) noexcept;

    /** Build a bandlimited 1024-sample cycle for an arbitrary Stage 1 divider parameter set at f0Hz. */
    static void buildStageTable(const spice_tables::Stage1DividerOdeParams& p,
                                double f0Hz,
                                double sampleRateOs,
                                std::array<double, kTableSize>& outTable) noexcept;

    /** Cubic-interpolate a periodic kTableSize wavetable at normalized phase in [0, 1). */
    [[nodiscard]] static double readTableCubic(const std::array<double, kTableSize>& table, double phase) noexcept;

private:
    void updateFrequencies() noexcept;
    void rebuildTables() noexcept;

    double sampleRateOs_{96000.0};
    double a4Hz_{440.0};
    bool authentic13Tuning_{true};

    std::array<double, kNumPitches> phases_{};
    std::array<double, kNumPitches> freqsHz_{};
    std::array<double, kNumPitches> phaseIncs_{};
    std::vector<std::array<double, kTableSize>> tables_;
};

} // namespace et5m::dsp
