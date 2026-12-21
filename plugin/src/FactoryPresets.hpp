#pragma once

#include "PluginParameters.hpp"

#include <array>

namespace et5m::plugin {

struct FactoryPreset {
    const char* name;
    std::array<bool, et5m::dsp::NUM_STOPS> stops; // U: Diap, Flt, Vln, Obo, Trp | L: Diap, Cel, Hrn | P: Brd, Trb
    bool tremolo;
    bool vibrato;
    bool upperSustain;
    bool pedalSustain;
    float manualBalance;
    float pedalVolume;
    float hallTone;
    float repeatSpeed;
    float sustainTimeMs;
};

inline constexpr std::array<FactoryPreset, 5> kFactoryPresets = {{
    FactoryPreset{"01. Full 1965 Console",        {{1,1,1,0,1, 1,1,1, 1,1}}, false, true,  false, false, 0.50f, 0.85f, 0.22f, 0.50f, 650.0f},
    FactoryPreset{"02. Mellow Flute & Diapason",  {{1,1,0,0,0, 1,0,0, 1,0}}, false, false, false, false, 0.52f, 0.85f, 0.00f, 0.45f, 650.0f},
    FactoryPreset{"03. Strings & Oboe Vibrato",   {{0,0,1,1,0, 0,1,0, 1,0}}, false, true,  false, false, 0.55f, 0.82f, 0.35f, 0.42f, 650.0f},
    FactoryPreset{"04. Brassy Trumpet & Horn",    {{0,0,0,0,1, 0,0,1, 0,1}}, false, false, false, false, 0.50f, 0.88f, 0.15f, 0.48f, 650.0f},
    FactoryPreset{"05. Ballad Sustain & Hall",    {{1,1,1,0,0, 1,0,0, 1,0}}, false, true,  true,  true,  0.55f, 0.85f, 0.42f, 0.30f, 720.0f}
}};

void applyFactoryPreset(juce::AudioProcessorValueTreeState& apvts, int presetIndex);
void clearAllToneAndEffectTablets(juce::AudioProcessorValueTreeState& apvts);

} // namespace et5m::plugin
