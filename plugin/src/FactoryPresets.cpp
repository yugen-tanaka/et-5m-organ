#include "FactoryPresets.hpp"

namespace et5m::plugin {

void applyFactoryPreset(juce::AudioProcessorValueTreeState& apvts, int presetIndex) {
    if (presetIndex < 0 || presetIndex >= static_cast<int>(kFactoryPresets.size())) {
        return;
    }
    const auto& p = kFactoryPresets[static_cast<std::size_t>(presetIndex)];
    auto setVal = [&](const char* id, float val) {
        if (auto* param = apvts.getParameter(id)) {
            param->setValueNotifyingHost(param->convertTo0to1(val));
        }
    };

    static constexpr std::array<const char*, et5m::dsp::NUM_STOPS> kIds = {
        param_ids::upperDiapason, param_ids::upperFlute, param_ids::upperViolin,
        param_ids::upperOboe, param_ids::upperTrumpet,
        param_ids::lowerDiapason, param_ids::lowerCello, param_ids::lowerHorn,
        param_ids::pedalBourdon, param_ids::pedalTrombone
    };
    for (std::size_t i = 0; i < et5m::dsp::NUM_STOPS; ++i) {
        setVal(kIds[i], p.stops[i] ? 1.0f : 0.0f);
    }
    setVal(param_ids::tremolo,       p.tremolo ? 1.0f : 0.0f);
    setVal(param_ids::vibrato,       p.vibrato ? 1.0f : 0.0f);
    setVal(param_ids::upperSustain,  p.upperSustain ? 1.0f : 0.0f);
    setVal(param_ids::pedalSustain,  p.pedalSustain ? 1.0f : 0.0f);
    setVal(param_ids::manualBalance, p.manualBalance);
    setVal(param_ids::pedalVolume,   p.pedalVolume);
    setVal(param_ids::hallTone,      p.hallTone);
    setVal(param_ids::repeatSpeed,   p.repeatSpeed);
    setVal(param_ids::sustainTimeMs, p.sustainTimeMs);
    setVal(param_ids::authentic13Tuning, 1.0f);
}

void clearAllToneAndEffectTablets(juce::AudioProcessorValueTreeState& apvts) {
    auto off = [&](const char* id) {
        if (auto* param = apvts.getParameter(id)) {
            param->setValueNotifyingHost(0.0f);
        }
    };
    for (const char* id : {
             param_ids::upperDiapason, param_ids::upperFlute, param_ids::upperViolin,
             param_ids::upperOboe, param_ids::upperTrumpet,
             param_ids::lowerDiapason, param_ids::lowerCello, param_ids::lowerHorn,
             param_ids::pedalBourdon, param_ids::pedalTrombone,
             param_ids::tremolo, param_ids::vibrato,
             param_ids::pedalSustain, param_ids::upperSustain
         }) {
        off(id);
    }
}

} // namespace et5m::plugin
