#include "PluginProcessor.hpp"
#include "PluginEditor.hpp"

#include <algorithm>
#include <array>

namespace et5m::plugin {

ET5MAudioProcessor::ET5MAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts_(*this, nullptr, "ET5M_STATE", createParameterLayout()),
      activeNotes_(16 * 128) {
    rawParams_.bind(apvts_);
    engine_.prepare(48000.0);
    engine_.setState(rawParams_.readEngineState());
    router_.setConfig(rawParams_.readMidiConfig());
}

void ET5MAudioProcessor::prepareToPlay(double sampleRate, int /*samplesPerBlock*/) {
    engine_.prepare(sampleRate);
    engine_.setState(rawParams_.readEngineState());
    router_.setConfig(rawParams_.readMidiConfig());
    releaseAllTrackedNotes();
    cc11Expression_ = 1.0;
    cc7Volume_ = 1.0;
    cc64Sustain_ = false;
    updateTelemetryCounters();
    mainRms_.store(0.0f, std::memory_order_relaxed);
}

void ET5MAudioProcessor::releaseResources() {
    releaseAllTrackedNotes();
    updateTelemetryCounters();
    mainRms_.store(0.0f, std::memory_order_relaxed);
}

bool ET5MAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    if (layouts.getMainInputChannelSet() != juce::AudioChannelSet::disabled()) {
        return false;
    }
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono()
        && layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo()) {
        return false;
    }
    return (layouts.outputBuses.size() == 1);
}

void ET5MAudioProcessor::releaseAllTrackedNotes() noexcept {
    engine_.allNotesOff();
    for (auto& slot : activeNotes_) {
        slot.count = 0;
    }
}

void ET5MAudioProcessor::handleMidiMessage(const juce::MidiMessage& msg) noexcept {
    if (msg.isNoteOn()) {
        const int chIdx = std::clamp(msg.getChannel() - 1, 0, 15);
        const int rawNote = std::clamp(msg.getNoteNumber(), 0, 127);
        auto& slot = activeNotes_[static_cast<std::size_t>(chIdx * 128 + rawNote)];

        // Release any prior target latched on this exact (ch, note) first
        for (uint8_t i = 0; i < slot.count; ++i) {
            if (slot.targets[i].valid) {
                engine_.noteOff(slot.targets[i].manual, slot.targets[i].midiNote);
            }
        }
        slot.count = 0;

        std::array<et5m::dsp::RoutedNote, 3> routed{};
        const int n = router_.routeNote(msg.getChannel(), rawNote, routed);
        for (int i = 0; i < n && i < 3; ++i) {
            if (routed[static_cast<std::size_t>(i)].valid) {
                engine_.noteOn(routed[static_cast<std::size_t>(i)].manual,
                               routed[static_cast<std::size_t>(i)].midiNote);
                slot.targets[slot.count++] = routed[static_cast<std::size_t>(i)];
            }
        }
    } else if (msg.isNoteOff()) {
        const int chIdx = std::clamp(msg.getChannel() - 1, 0, 15);
        const int rawNote = std::clamp(msg.getNoteNumber(), 0, 127);
        auto& slot = activeNotes_[static_cast<std::size_t>(chIdx * 128 + rawNote)];
        if (slot.count > 0) {
            for (uint8_t i = 0; i < slot.count; ++i) {
                if (slot.targets[i].valid) {
                    engine_.noteOff(slot.targets[i].manual, slot.targets[i].midiNote);
                }
            }
            slot.count = 0;
        } else {
            std::array<et5m::dsp::RoutedNote, 3> routed{};
            const int n = router_.routeNote(msg.getChannel(), rawNote, routed);
            for (int i = 0; i < n; ++i) {
                if (routed[static_cast<std::size_t>(i)].valid) {
                    engine_.noteOff(routed[static_cast<std::size_t>(i)].manual,
                                    routed[static_cast<std::size_t>(i)].midiNote);
                }
            }
        }
    } else if (msg.isController()) {
        const int cc = msg.getControllerNumber();
        const int val = msg.getControllerValue();
        if (cc == 11) {
            cc11Expression_ = static_cast<double>(val) / 127.0;
        } else if (cc == 7) {
            cc7Volume_ = static_cast<double>(val) / 127.0;
        } else if (cc == 64) {
            cc64Sustain_ = (val >= 64);
        } else if (cc == 120 || cc == 123) {
            releaseAllTrackedNotes();
            cc64Sustain_ = false;
        }
    } else if (msg.isAllNotesOff() || msg.isAllSoundOff()) {
        releaseAllTrackedNotes();
        cc64Sustain_ = false;
    }
}

void ET5MAudioProcessor::updateTelemetryCounters() noexcept {
    int upCnt = 0;
    for (int k = 0; k < et5m::dsp::UpperManual::kNumKeys; ++k) {
        if (engine_.isKeyActive(et5m::dsp::ManualTarget::Upper, et5m::dsp::UpperManual::kFirstMidi + k)) {
            ++upCnt;
        }
    }
    int loCnt = 0;
    for (int k = 0; k < et5m::dsp::LowerManualAndMixer::kNumKeys; ++k) {
        if (engine_.isKeyActive(et5m::dsp::ManualTarget::Lower, et5m::dsp::LowerManualAndMixer::kFirstMidi + k)) {
            ++loCnt;
        }
    }
    int pedMidi = -1;
    for (int k = et5m::dsp::PedalManual::kNumKeys - 1; k >= 0; --k) {
        const int m = et5m::dsp::PedalManual::kFirstMidi + k;
        if (engine_.isKeyActive(et5m::dsp::ManualTarget::Pedal, m)) {
            pedMidi = m;
            break;
        }
    }
    upperActiveNotes_.store(upCnt, std::memory_order_relaxed);
    lowerActiveNotes_.store(loCnt, std::memory_order_relaxed);
    pedalActiveMidi_.store(pedMidi, std::memory_order_relaxed);
}

void ET5MAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    juce::ScopedNoDenormals noDenormals;

    const int totalSamples = buffer.getNumSamples();
    const int numOutChannels = buffer.getNumChannels();
    if (totalSamples <= 0 || numOutChannels <= 0) {
        return;
    }

    router_.setConfig(rawParams_.readMidiConfig());

    auto applyState = [&]() noexcept {
        et5m::dsp::EngineState st = rawParams_.readEngineState();
        st.expression = std::clamp(st.expression * cc11Expression_, 0.0, 1.0);
        st.masterVolume = std::clamp(st.masterVolume * cc7Volume_, 0.0, 1.0);
        if (cc64Sustain_) {
            st.kneeSustain = true;
        }
        engine_.setState(st);
    };

    applyState();

    float* ch0 = buffer.getWritePointer(0);
    float* ch1 = (numOutChannels > 1) ? buffer.getWritePointer(1) : nullptr;

    int sampleCursor = 0;
    for (const auto metadata : midiMessages) {
        const int eventPos = std::clamp(metadata.samplePosition, sampleCursor, totalSamples);
        if (eventPos > sampleCursor) {
            const int sliceLen = eventPos - sampleCursor;
            engine_.processBlock(ch0 + sampleCursor,
                                 (ch1 != nullptr) ? (ch1 + sampleCursor) : nullptr,
                                 sliceLen);
            sampleCursor = eventPos;
        }
        handleMidiMessage(metadata.getMessage());
        applyState();
    }

    if (sampleCursor < totalSamples) {
        engine_.processBlock(ch0 + sampleCursor,
                             (ch1 != nullptr) ? (ch1 + sampleCursor) : nullptr,
                             totalSamples - sampleCursor);
    }

    for (int ch = 2; ch < numOutChannels; ++ch) {
        buffer.copyFrom(ch, 0, buffer, 0, 0, totalSamples);
    }

    updateTelemetryCounters();
    mainRms_.store(static_cast<float>(engine_.getLastRmsLevel()), std::memory_order_relaxed);
}

int ET5MAudioProcessor::getNumPrograms() {
    return static_cast<int>(kFactoryPresets.size());
}

int ET5MAudioProcessor::getCurrentProgram() {
    return currentProgram_;
}

void ET5MAudioProcessor::setCurrentProgram(int index) {
    if (index < 0 || index >= getNumPrograms()) {
        return;
    }
    currentProgram_ = index;
    cc11Expression_ = 1.0;
    cc7Volume_ = 1.0;
    cc64Sustain_ = false;
    applyFactoryPreset(apvts_, index);
}

const juce::String ET5MAudioProcessor::getProgramName(int index) {
    if (index >= 0 && index < getNumPrograms()) {
        return kFactoryPresets[static_cast<std::size_t>(index)].name;
    }
    return {};
}

void ET5MAudioProcessor::getStateInformation(juce::MemoryBlock& destData) {
    const auto state = apvts_.copyState();
    if (const auto xml = state.createXml()) {
        xml->setAttribute("presetIndex", currentProgram_);
        copyXmlToBinary(*xml, destData);
    }
}

void ET5MAudioProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (const auto xmlState = getXmlFromBinary(data, sizeInBytes)) {
        if (xmlState->hasTagName(apvts_.state.getType())) {
            currentProgram_ = std::clamp(xmlState->getIntAttribute("presetIndex", 0), 0, getNumPrograms() - 1);
            apvts_.replaceState(juce::ValueTree::fromXml(*xmlState));
        }
    }
}

juce::AudioProcessorEditor* ET5MAudioProcessor::createEditor() {
    return new ET5MAudioProcessorEditor(*this);
}

} // namespace et5m::plugin

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new et5m::plugin::ET5MAudioProcessor();
}
