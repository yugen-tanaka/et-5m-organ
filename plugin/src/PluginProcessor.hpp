#pragma once

#include "FactoryPresets.hpp"
#include "PluginParameters.hpp"
#include "et5m/ET5MEngine.hpp"
#include "et5m/MidiRouter.hpp"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

namespace et5m::plugin {

class ET5MAudioProcessor final : public juce::AudioProcessor {
public:
    ET5MAudioProcessor();
    ~ET5MAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 1.5; }

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& apvts() noexcept { return apvts_; }

    [[nodiscard]] float mainBusRms() const noexcept { return mainRms_.load(std::memory_order_relaxed); }
    [[nodiscard]] int activeUpperNotes() const noexcept { return upperActiveNotes_.load(std::memory_order_relaxed); }
    [[nodiscard]] int activeLowerNotes() const noexcept { return lowerActiveNotes_.load(std::memory_order_relaxed); }
    [[nodiscard]] int activePedalMidi() const noexcept { return pedalActiveMidi_.load(std::memory_order_relaxed); }

private:
    struct ActiveMidiSlot {
        uint8_t count{0};
        std::array<et5m::dsp::RoutedNote, 3> targets{};
    };

    void handleMidiMessage(const juce::MidiMessage& msg) noexcept;
    void releaseAllTrackedNotes() noexcept;
    void updateTelemetryCounters() noexcept;

    juce::AudioProcessorValueTreeState apvts_;
    CachedParameterPointers rawParams_{};
    int currentProgram_{0};

    et5m::dsp::ET5MEngine engine_{};
    et5m::dsp::MidiRouter router_{};

    // Per (channel 0..15, note 0..127) routed-target memory prevents stuck notes if MIDI config changes mid-note
    std::vector<ActiveMidiSlot> activeNotes_;

    double cc11Expression_{1.0};
    double cc7Volume_{1.0};
    bool cc64Sustain_{false};

    std::atomic<float> mainRms_{0.0f};
    std::atomic<int> upperActiveNotes_{0};
    std::atomic<int> lowerActiveNotes_{0};
    std::atomic<int> pedalActiveMidi_{-1};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ET5MAudioProcessor)
};

} // namespace et5m::plugin
