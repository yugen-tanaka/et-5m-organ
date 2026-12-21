#include "PluginParameters.hpp"

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

namespace et5m::plugin {

namespace {

int choiceIndexToMidiChannel(int idx) noexcept {
    return (idx >= 17) ? -1 : std::clamp(idx, 0, 16);
}

} // namespace

juce::StringArray makeManualMidiChannelChoices() {
    juce::StringArray arr;
    arr.add("Omni");
    for (int ch = 1; ch <= 16; ++ch) {
        arr.add("Ch " + juce::String(ch));
    }
    arr.add("Off");
    return arr;
}

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout() {
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

    auto addBool = [&](const char* id, const char* name, bool def) {
        p.push_back(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{id, 1}, name, def));
    };
    auto addFloat = [&](const char* id, const char* name, float mn, float mx, float step, float def) {
        p.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{id, 1}, name, juce::NormalisableRange<float>(mn, mx, step), def));
    };

    // 10 Tone Tablets
    addBool(param_ids::upperDiapason, "Upper Diapason", false);
    addBool(param_ids::upperFlute,    "Upper Flute",    true);
    addBool(param_ids::upperViolin,   "Upper Violin",   false);
    addBool(param_ids::upperOboe,     "Upper Oboe",     false);
    addBool(param_ids::upperTrumpet,  "Upper Trumpet",  false);

    addBool(param_ids::lowerDiapason, "Lower Diapason", true);
    addBool(param_ids::lowerCello,    "Lower Cello",    false);
    addBool(param_ids::lowerHorn,     "Lower Horn",     false);

    addBool(param_ids::pedalBourdon,  "Pedal Bourdon",  true);
    addBool(param_ids::pedalTrombone, "Pedal Trombone", false);

    // 4 Effects & Sustain Tablets (Knee Lever is physical MIDI CC#64 switch, not a console tablet)
    addBool(param_ids::tremolo,      "Tremolo",       false);
    addBool(param_ids::vibrato,      "Vibrato",       false);
    addBool(param_ids::pedalSustain, "Pedal Sustain", false);
    addBool(param_ids::upperSustain, "Upper Sustain", false);

    // 7 Console Controls
    addFloat(param_ids::hallTone,      "Hall Tone",         0.0f, 1.0f, 0.001f, 0.22f);
    addFloat(param_ids::pedalVolume,   "Pedal Volume",      0.0f, 1.0f, 0.001f, 0.85f);
    addFloat(param_ids::repeatSpeed,   "Repeat Speed",      0.0f, 1.0f, 0.001f, 0.50f);
    addFloat(param_ids::manualBalance, "Manual Balance",    0.0f, 1.0f, 0.001f, 0.50f);
    addFloat(param_ids::sustainTimeMs, "Sustain Time (ms)", 80.0f, 900.0f, 0.5f, 650.0f);
    addFloat(param_ids::expression,    "Expression",        0.0f, 1.0f, 0.001f, 1.00f);
    addFloat(param_ids::masterVolume,  "Master Volume",     0.0f, 1.0f, 0.001f, 0.85f);

    // Calibration (Tube Amp, Cabinet, and A4 Tuning are intentionally omitted pending hardware measurements)
    addBool (param_ids::authentic13Tuning, "Authentic 1/3 Fifth",   true);

    // 11 MIDI Routing & Split Parameters
    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{param_ids::midiMode, 1}, "MIDI Mode",
        juce::StringArray{"Multi-Channel", "Single-Keyboard Split"}, 0));

    const auto chChoices = makeManualMidiChannelChoices();
    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{param_ids::upperMidiCh, 1}, "Upper MIDI Channel", chChoices, 1));
    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{param_ids::lowerMidiCh, 1}, "Lower MIDI Channel", chChoices, 2));
    p.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{param_ids::pedalMidiCh, 1}, "Pedal MIDI Channel", chChoices, 3));

    p.push_back(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{param_ids::upperOctave, 1}, "Upper Octave Shift", -2, 2, 0));
    p.push_back(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{param_ids::lowerOctave, 1}, "Lower Octave Shift", -2, 2, 0));
    p.push_back(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{param_ids::pedalOctave, 1}, "Pedal Octave Shift", -2, 2, 0));
    p.push_back(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{param_ids::pedalSplitMax, 1}, "Pedal Split Top MIDI", 36, 59, 47));
    p.push_back(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{param_ids::lowerSplitMax, 1}, "Upper Split Min MIDI", 48, 72, 60));
    addBool(param_ids::foldPedalOctave, "Fold Pedal Octave", true);
    addBool(param_ids::clampKeyRange,   "Clamp Hardware Key Range", true);

    return {p.begin(), p.end()};
}

void CachedParameterPointers::bind(juce::AudioProcessorValueTreeState& apvts) noexcept {
    static constexpr std::array<const char*, et5m::dsp::NUM_STOPS> kStopParamIds = {
        param_ids::upperDiapason,
        param_ids::upperFlute,
        param_ids::upperViolin,
        param_ids::upperOboe,
        param_ids::upperTrumpet,
        param_ids::lowerDiapason,
        param_ids::lowerCello,
        param_ids::lowerHorn,
        param_ids::pedalBourdon,
        param_ids::pedalTrombone,
    };
    for (std::size_t i = 0; i < et5m::dsp::NUM_STOPS; ++i) {
        stops[i] = apvts.getRawParameterValue(kStopParamIds[i]);
    }
    tremolo           = apvts.getRawParameterValue(param_ids::tremolo);
    vibrato           = apvts.getRawParameterValue(param_ids::vibrato);
    pedalSustain      = apvts.getRawParameterValue(param_ids::pedalSustain);
    upperSustain      = apvts.getRawParameterValue(param_ids::upperSustain);

    hallTone          = apvts.getRawParameterValue(param_ids::hallTone);
    pedalVolume       = apvts.getRawParameterValue(param_ids::pedalVolume);
    repeatSpeed       = apvts.getRawParameterValue(param_ids::repeatSpeed);
    manualBalance     = apvts.getRawParameterValue(param_ids::manualBalance);
    sustainTimeMs     = apvts.getRawParameterValue(param_ids::sustainTimeMs);
    expression        = apvts.getRawParameterValue(param_ids::expression);
    masterVolume      = apvts.getRawParameterValue(param_ids::masterVolume);

    authentic13Tuning = apvts.getRawParameterValue(param_ids::authentic13Tuning);

    midiMode          = apvts.getRawParameterValue(param_ids::midiMode);
    upperMidiCh       = apvts.getRawParameterValue(param_ids::upperMidiCh);
    lowerMidiCh       = apvts.getRawParameterValue(param_ids::lowerMidiCh);
    pedalMidiCh       = apvts.getRawParameterValue(param_ids::pedalMidiCh);
    upperOctave       = apvts.getRawParameterValue(param_ids::upperOctave);
    lowerOctave       = apvts.getRawParameterValue(param_ids::lowerOctave);
    pedalOctave       = apvts.getRawParameterValue(param_ids::pedalOctave);
    pedalSplitMax     = apvts.getRawParameterValue(param_ids::pedalSplitMax);
    lowerSplitMax     = apvts.getRawParameterValue(param_ids::lowerSplitMax);
    foldPedalOctave   = apvts.getRawParameterValue(param_ids::foldPedalOctave);
    clampKeyRange     = apvts.getRawParameterValue(param_ids::clampKeyRange);
}

et5m::dsp::EngineState CachedParameterPointers::readEngineState() const noexcept {
    et5m::dsp::EngineState st;
    for (std::size_t i = 0; i < et5m::dsp::NUM_STOPS; ++i) {
        st.activeStops[i] = (stops[i]->load(std::memory_order_relaxed) >= 0.5f);
    }
    st.tremoloOn         = (tremolo->load(std::memory_order_relaxed) >= 0.5f);
    st.vibratoOn         = (vibrato->load(std::memory_order_relaxed) >= 0.5f);
    st.pedalSustain      = (pedalSustain->load(std::memory_order_relaxed) >= 0.5f);
    st.upperSustain      = (upperSustain->load(std::memory_order_relaxed) >= 0.5f);
    st.hallTone          = static_cast<double>(hallTone->load(std::memory_order_relaxed));
    st.pedalVolume       = static_cast<double>(pedalVolume->load(std::memory_order_relaxed));
    st.repeatSpeed       = static_cast<double>(repeatSpeed->load(std::memory_order_relaxed));
    st.manualBalance     = static_cast<double>(manualBalance->load(std::memory_order_relaxed));
    st.sustainTimeMs     = static_cast<double>(sustainTimeMs->load(std::memory_order_relaxed));
    st.expression        = static_cast<double>(expression->load(std::memory_order_relaxed));
    st.masterVolume      = static_cast<double>(masterVolume->load(std::memory_order_relaxed));
    st.authentic13Tuning = (authentic13Tuning->load(std::memory_order_relaxed) >= 0.5f);
    return st;
}

et5m::dsp::MidiRoutingConfig CachedParameterPointers::readMidiConfig() const noexcept {
    et5m::dsp::MidiRoutingConfig cfg;
    auto rdInt = [](std::atomic<float>* ptr) noexcept -> int {
        return static_cast<int>(std::lround(ptr->load(std::memory_order_relaxed)));
    };
    cfg.singleKeyboardSplit = (rdInt(midiMode) == 1);
    cfg.upperChannel = choiceIndexToMidiChannel(rdInt(upperMidiCh));
    cfg.lowerChannel = choiceIndexToMidiChannel(rdInt(lowerMidiCh));
    cfg.pedalChannel = choiceIndexToMidiChannel(rdInt(pedalMidiCh));
    cfg.upperOctaveShift = rdInt(upperOctave);
    cfg.lowerOctaveShift = rdInt(lowerOctave);
    cfg.pedalOctaveShift = rdInt(pedalOctave);
    cfg.pedalSplitTopMidi = rdInt(pedalSplitMax);
    cfg.splitPointMidi = std::max(cfg.pedalSplitTopMidi + 1, rdInt(lowerSplitMax));
    cfg.pedalOctaveFold = (foldPedalOctave->load(std::memory_order_relaxed) >= 0.5f);
    cfg.clampToHardwareRange = (clampKeyRange->load(std::memory_order_relaxed) >= 0.5f);
    return cfg;
}

} // namespace et5m::plugin
