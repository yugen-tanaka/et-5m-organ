#pragma once

#include "et5m/ET5MEngine.hpp"
#include "et5m/MidiRouter.hpp"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>

namespace et5m::plugin {

namespace param_ids {
// Upper Manual Tone Tablets (5)
inline constexpr const char* upperDiapason = "upper_diapason";
inline constexpr const char* upperFlute    = "upper_flute";
inline constexpr const char* upperViolin   = "upper_violin";
inline constexpr const char* upperOboe     = "upper_oboe";
inline constexpr const char* upperTrumpet  = "upper_trumpet";

// Lower Manual Tone Tablets (3)
inline constexpr const char* lowerDiapason = "lower_diapason";
inline constexpr const char* lowerCello    = "lower_cello";
inline constexpr const char* lowerHorn     = "lower_horn";

// Pedal Tone Tablets (2)
inline constexpr const char* pedalBourdon  = "pedal_bourdon";
inline constexpr const char* pedalTrombone = "pedal_trombone";

// Effects & Sustain Tablets (4)
inline constexpr const char* tremolo      = "tremolo";
inline constexpr const char* vibrato      = "vibrato";
inline constexpr const char* pedalSustain = "pedal_sustain";
inline constexpr const char* upperSustain = "upper_sustain";

// Console Controls (7)
inline constexpr const char* hallTone      = "hall_tone";
inline constexpr const char* pedalVolume   = "pedal_volume";
inline constexpr const char* repeatSpeed   = "repeat_speed";
inline constexpr const char* manualBalance = "manual_balance";
inline constexpr const char* sustainTimeMs = "sustain_time_ms";
inline constexpr const char* expression    = "expression";
inline constexpr const char* masterVolume  = "master_volume";

// Calibration (1)
inline constexpr const char* authentic13Tuning = "authentic_13_tuning";

// MIDI Routing & Split Configuration (11)
inline constexpr const char* midiMode        = "midi_mode";
inline constexpr const char* upperMidiCh     = "upper_midi_ch";
inline constexpr const char* lowerMidiCh     = "lower_midi_ch";
inline constexpr const char* pedalMidiCh     = "pedal_midi_ch";
inline constexpr const char* upperOctave     = "upper_octave";
inline constexpr const char* lowerOctave     = "lower_octave";
inline constexpr const char* pedalOctave     = "pedal_octave";
inline constexpr const char* pedalSplitMax   = "pedal_split_max";
inline constexpr const char* lowerSplitMax   = "lower_split_max";
inline constexpr const char* foldPedalOctave = "fold_pedal_octave";
inline constexpr const char* clampKeyRange   = "clamp_key_range";
} // namespace param_ids

juce::StringArray makeManualMidiChannelChoices();
juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

struct CachedParameterPointers {
    std::array<std::atomic<float>*, et5m::dsp::NUM_STOPS> stops{};
    std::atomic<float>* tremolo{nullptr};
    std::atomic<float>* vibrato{nullptr};
    std::atomic<float>* pedalSustain{nullptr};
    std::atomic<float>* upperSustain{nullptr};

    std::atomic<float>* hallTone{nullptr};
    std::atomic<float>* pedalVolume{nullptr};
    std::atomic<float>* repeatSpeed{nullptr};
    std::atomic<float>* manualBalance{nullptr};
    std::atomic<float>* sustainTimeMs{nullptr};
    std::atomic<float>* expression{nullptr};
    std::atomic<float>* masterVolume{nullptr};

    std::atomic<float>* authentic13Tuning{nullptr};

    std::atomic<float>* midiMode{nullptr};
    std::atomic<float>* upperMidiCh{nullptr};
    std::atomic<float>* lowerMidiCh{nullptr};
    std::atomic<float>* pedalMidiCh{nullptr};
    std::atomic<float>* upperOctave{nullptr};
    std::atomic<float>* lowerOctave{nullptr};
    std::atomic<float>* pedalOctave{nullptr};
    std::atomic<float>* pedalSplitMax{nullptr};
    std::atomic<float>* lowerSplitMax{nullptr};
    std::atomic<float>* foldPedalOctave{nullptr};
    std::atomic<float>* clampKeyRange{nullptr};

    void bind(juce::AudioProcessorValueTreeState& apvts) noexcept;
    [[nodiscard]] et5m::dsp::EngineState readEngineState() const noexcept;
    [[nodiscard]] et5m::dsp::MidiRoutingConfig readMidiConfig() const noexcept;
};

} // namespace et5m::plugin
