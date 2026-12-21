#include "PluginEditor.hpp"
#include "PluginProcessor.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <juce_graphics/juce_graphics.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <cmath>
#include <memory>

static_assert(sizeof(et5m::plugin::ET5MAudioProcessor) < 128 * 1024,
              "ET5MAudioProcessor inline footprint must stay stack-safe");

namespace {

void setParamNormalized(juce::AudioProcessorValueTreeState& apvts, const char* id, float plainVal) {
    if (auto* p = apvts.getParameter(id)) {
        p->setValueNotifyingHost(p->convertTo0to1(plainVal));
    }
}

void setChoiceIndex(juce::AudioProcessorValueTreeState& apvts, const char* id, int idx) {
    if (auto* p = apvts.getParameter(id)) {
        p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(idx)));
    }
}

float channelRms(const juce::AudioBuffer<float>& buf, int ch) {
    if (ch >= buf.getNumChannels() || buf.getNumSamples() <= 0) {
        return 0.0f;
    }
    return buf.getRMSLevel(ch, 0, buf.getNumSamples());
}

} // namespace

TEST_CASE("ET5M Plugin: Mono/Stereo single-bus layout, omitted unmeasured params, and polyphonic headroom", "[plugin][buses]") {
    et5m::plugin::ET5MAudioProcessor proc;
    REQUIRE(proc.getBusCount(true) == 0);
    REQUIRE(proc.getBusCount(false) == 1);
    REQUIRE(proc.getTotalNumOutputChannels() == 2);

    // Tube Amp, Cabinet, and A4 Tuning are intentionally omitted pending hardware measurements
    REQUIRE(proc.apvts().getParameter("cabinet_mix") == nullptr);
    REQUIRE(proc.apvts().getParameter("tube_amount") == nullptr);
    REQUIRE(proc.apvts().getParameter("amp_cab_bypass") == nullptr);
    REQUIRE(proc.apvts().getParameter("a4_hz") == nullptr);

    {
        juce::AudioProcessor::BusesLayout stereoLayout;
        stereoLayout.outputBuses.add(juce::AudioChannelSet::stereo());
        REQUIRE(proc.isBusesLayoutSupported(stereoLayout));

        juce::AudioProcessor::BusesLayout monoLayout;
        monoLayout.outputBuses.add(juce::AudioChannelSet::mono());
        REQUIRE(proc.isBusesLayoutSupported(monoLayout));

        juce::AudioProcessor::BusesLayout lcrLayout;
        lcrLayout.outputBuses.add(juce::AudioChannelSet::createLCR());
        REQUIRE_FALSE(proc.isBusesLayoutSupported(lcrLayout));

        juce::AudioProcessor::BusesLayout multiBusLayout;
        multiBusLayout.outputBuses.add(juce::AudioChannelSet::stereo());
        multiBusLayout.outputBuses.add(juce::AudioChannelSet::stereo());
        REQUIRE_FALSE(proc.isBusesLayoutSupported(multiBusLayout));
    }

    auto renderPoly = [](int numChannels) -> juce::AudioBuffer<float> {
        et5m::plugin::ET5MAudioProcessor p;
        p.prepareToPlay(48000.0, 1024);
        p.setCurrentProgram(0); // 01. Full 1965 Console
        juce::MidiBuffer midiOn;
        for (int n : {60, 64, 67, 72}) midiOn.addEvent(juce::MidiMessage::noteOn(1, n, static_cast<juce::uint8>(100)), 0);
        for (int n : {48, 52, 55}) midiOn.addEvent(juce::MidiMessage::noteOn(2, n, static_cast<juce::uint8>(100)), 0);
        midiOn.addEvent(juce::MidiMessage::noteOn(3, 36, static_cast<juce::uint8>(100)), 0);
        juce::AudioBuffer<float> buf(numChannels, 4096);
        p.processBlock(buf, midiOn);
        return buf;
    };

    for (int chCount : {1, 2}) {
        const auto buf = renderPoly(chCount);
        REQUIRE(channelRms(buf, 0) > 1e-3f);
        float maxAbs = 0.0f;
        bool allFinite = true;
        for (int ch = 0; ch < chCount; ++ch) {
            const float* ptr = buf.getReadPointer(ch);
            for (int i = 0; i < buf.getNumSamples(); ++i) {
                allFinite = allFinite && std::isfinite(ptr[i]);
                maxAbs = std::max(maxAbs, std::abs(ptr[i]));
            }
        }
        REQUIRE(allFinite);
        REQUIRE(maxAbs < 0.96f);
    }
}

TEST_CASE("ET5M Plugin: MIDI channel routing, Single-Keyboard Split, and stuck-note protection", "[plugin][midi]") {
    et5m::plugin::ET5MAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    auto& apvts = proc.apvts();

    // Custom Multi-Channel assignment: Upper=Ch 5, Lower=Ch 6, Pedal=Ch 7
    setChoiceIndex(apvts, et5m::plugin::param_ids::midiMode, 0);
    setChoiceIndex(apvts, et5m::plugin::param_ids::upperMidiCh, 5);
    setChoiceIndex(apvts, et5m::plugin::param_ids::lowerMidiCh, 6);
    setChoiceIndex(apvts, et5m::plugin::param_ids::pedalMidiCh, 7);

    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(5, 72, static_cast<juce::uint8>(100)), 0);
    midi.addEvent(juce::MidiMessage::noteOn(6, 52, static_cast<juce::uint8>(100)), 0);
    midi.addEvent(juce::MidiMessage::noteOn(7, 40, static_cast<juce::uint8>(100)), 0);
    midi.addEvent(juce::MidiMessage::noteOn(1, 69, static_cast<juce::uint8>(100)), 0);

    juce::AudioBuffer<float> buf(2, 512);
    proc.processBlock(buf, midi);
    REQUIRE(proc.activeUpperNotes() == 1);
    REQUIRE(proc.activeLowerNotes() == 1);
    REQUIRE(proc.activePedalMidi() == 40);

    // Live channel change before Note-Off must NOT cause stuck notes
    setChoiceIndex(apvts, et5m::plugin::param_ids::upperMidiCh, 10);
    setChoiceIndex(apvts, et5m::plugin::param_ids::lowerMidiCh, 11);
    setChoiceIndex(apvts, et5m::plugin::param_ids::pedalMidiCh, 12);

    juce::MidiBuffer midiOff;
    midiOff.addEvent(juce::MidiMessage::noteOff(5, 72), 0);
    midiOff.addEvent(juce::MidiMessage::noteOff(6, 52), 0);
    midiOff.addEvent(juce::MidiMessage::noteOff(7, 40), 0);
    proc.processBlock(buf, midiOff);
    REQUIRE(proc.activeUpperNotes() == 0);
    REQUIRE(proc.activeLowerNotes() == 0);
    REQUIRE(proc.activePedalMidi() == -1);

    // Switch to Single-Keyboard Split mode
    setChoiceIndex(apvts, et5m::plugin::param_ids::midiMode, 1);
    setParamNormalized(apvts, et5m::plugin::param_ids::pedalSplitMax, 47.0f);
    setParamNormalized(apvts, et5m::plugin::param_ids::lowerSplitMax, 60.0f);

    juce::MidiBuffer splitOn;
    splitOn.addEvent(juce::MidiMessage::noteOn(1, 41, static_cast<juce::uint8>(100)), 0);
    splitOn.addEvent(juce::MidiMessage::noteOn(1, 55, static_cast<juce::uint8>(100)), 0);
    splitOn.addEvent(juce::MidiMessage::noteOn(1, 67, static_cast<juce::uint8>(100)), 0);
    proc.processBlock(buf, splitOn);
    REQUIRE(proc.activePedalMidi() == 41);
    REQUIRE(proc.activeLowerNotes() == 1);
    REQUIRE(proc.activeUpperNotes() == 1);

    juce::MidiBuffer splitOff;
    splitOff.addEvent(juce::MidiMessage::noteOff(1, 41), 0);
    splitOff.addEvent(juce::MidiMessage::noteOff(1, 55), 0);
    splitOff.addEvent(juce::MidiMessage::noteOff(1, 67), 0);
    proc.processBlock(buf, splitOff);
    REQUIRE(proc.activePedalMidi() == -1);
    REQUIRE(proc.activeLowerNotes() == 0);
    REQUIRE(proc.activeUpperNotes() == 0);
}

TEST_CASE("ET5M Plugin: CC#11 Expression, CC#7 Volume, and CC#64 Knee Sustain", "[plugin][cc]") {
    auto measureTailRms = [](bool sendCc64Down) -> float {
        et5m::plugin::ET5MAudioProcessor proc;
        proc.prepareToPlay(48000.0, 512);
        setParamNormalized(proc.apvts(), et5m::plugin::param_ids::hallTone, 0.0f);
        setParamNormalized(proc.apvts(), et5m::plugin::param_ids::sustainTimeMs, 700.0f);
        juce::AudioBuffer<float> buf(2, 512);

        juce::MidiBuffer on;
        if (sendCc64Down) {
            on.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 0);
        }
        on.addEvent(juce::MidiMessage::noteOn(1, 69, static_cast<juce::uint8>(100)), 1);
        juce::MidiBuffer empty;
        for (int b = 0; b < 8; ++b) {
            proc.processBlock(buf, (b == 0) ? on : empty);
        }

        juce::MidiBuffer off;
        off.addEvent(juce::MidiMessage::noteOff(1, 69), 0);
        proc.processBlock(buf, off);

        for (int b = 0; b < 14; ++b) {
            proc.processBlock(buf, empty);
        }
        return channelRms(buf, 0);
    };

    const float rmsDryTail = measureTailRms(false);
    const float rmsSustainTail = measureTailRms(true);
    REQUIRE(rmsSustainTail > rmsDryTail * 4.0f);

    // KNEE LEVER tablet was removed; CC#64 controls Upper sustain only without moving UPPER SUSTAIN or affecting Pedal
    {
        auto measurePedalTail = [&](bool cc64On, bool pedSustTabletOn, bool checkParam) -> float {
            et5m::plugin::ET5MAudioProcessor kneeProc;
            kneeProc.prepareToPlay(48000.0, 512);
            REQUIRE(kneeProc.apvts().getParameter("knee_sustain") == nullptr);
            setParamNormalized(kneeProc.apvts(), et5m::plugin::param_ids::hallTone, 0.0f);
            setParamNormalized(kneeProc.apvts(), et5m::plugin::param_ids::upperFlute, 0.0f);
            setParamNormalized(kneeProc.apvts(), et5m::plugin::param_ids::lowerDiapason, 0.0f);
            setParamNormalized(kneeProc.apvts(), et5m::plugin::param_ids::pedalBourdon, 1.0f);
            setParamNormalized(kneeProc.apvts(), et5m::plugin::param_ids::pedalSustain, pedSustTabletOn ? 1.0f : 0.0f);

            juce::AudioBuffer<float> pBuf(2, 512);
            juce::MidiBuffer pOn, pOff, pEmpty;
            if (cc64On) {
                pOn.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 0);
            }
            pOn.addEvent(juce::MidiMessage::noteOn(3, 36, static_cast<juce::uint8>(100)), 1);
            for (int b = 0; b < 8; ++b) {
                kneeProc.processBlock(pBuf, (b == 0) ? pOn : pEmpty);
            }
            if (checkParam) {
                // UPPER SUSTAIN tablet parameter must remain unmoved
                REQUIRE(kneeProc.apvts().getRawParameterValue(et5m::plugin::param_ids::upperSustain)->load() < 0.5f);
            }
            pOff.addEvent(juce::MidiMessage::noteOff(3, 36), 0);
            kneeProc.processBlock(pBuf, pOff);
            for (int b = 0; b < 14; ++b) {
                kneeProc.processBlock(pBuf, pEmpty);
            }
            return channelRms(pBuf, 0);
        };

        const float pedalDry      = measurePedalTail(false, false, false);
        const float pedalWithCc64 = measurePedalTail(true,  false, true);
        const float pedalSust     = measurePedalTail(false, true,  false);
        REQUIRE_THAT(pedalWithCc64, Catch::Matchers::WithinRel(pedalDry, 0.01f));
        REQUIRE(pedalSust > pedalWithCc64 * 10.0f);
    }

    et5m::plugin::ET5MAudioProcessor proc;
    proc.prepareToPlay(48000.0, 1024);
    juce::AudioBuffer<float> bufFull(2, 2048);
    juce::MidiBuffer mFull;
    juce::MidiBuffer mEmpty;
    mFull.addEvent(juce::MidiMessage::noteOn(1, 69, static_cast<juce::uint8>(100)), 0);
    proc.processBlock(bufFull, mFull);
    proc.processBlock(bufFull, mEmpty);
    const float fullRms = channelRms(bufFull, 0);

    juce::AudioBuffer<float> bufQuiet(2, 2048);
    juce::MidiBuffer mCc;
    // CC#11=8 engages high-resistance dark CdS optical cell (~1 MOhm) + CC#7=64 (~-6 dB)
    mCc.addEvent(juce::MidiMessage::controllerEvent(1, 11, 8), 0);
    mCc.addEvent(juce::MidiMessage::controllerEvent(1, 7, 64), 0);
    proc.processBlock(bufQuiet, mCc);
    // Allow authentic 65 ms CdS optical photocell log-conductance decay (~256 ms) to settle
    for (int b = 0; b < 6; ++b) {
        proc.processBlock(bufQuiet, mEmpty);
    }
    const float quietRms = channelRms(bufQuiet, 0);
    REQUIRE(quietRms < fullRms * 0.25f);
    REQUIRE(quietRms > 1e-5f);
}

TEST_CASE("ET5M Plugin: 5 Factory Presets and XML state roundtrip", "[plugin][presets][state]") {
    et5m::plugin::ET5MAudioProcessor proc;
    REQUIRE(proc.getNumPrograms() == 5);

    for (int i = 0; i < proc.getNumPrograms(); ++i) {
        proc.setCurrentProgram(i);
        REQUIRE(proc.getCurrentProgram() == i);
        REQUIRE(proc.getProgramName(i).isNotEmpty());
    }

    proc.setCurrentProgram(3);
    setChoiceIndex(proc.apvts(), et5m::plugin::param_ids::midiMode, 1);
    setChoiceIndex(proc.apvts(), et5m::plugin::param_ids::upperMidiCh, 9);
    setParamNormalized(proc.apvts(), et5m::plugin::param_ids::pedalSplitMax, 45.0f);
    setParamNormalized(proc.apvts(), et5m::plugin::param_ids::hallTone, 0.42f);

    juce::MemoryBlock stateBlock;
    proc.getStateInformation(stateBlock);
    REQUIRE(stateBlock.getSize() > 64);

    et5m::plugin::ET5MAudioProcessor restored;
    restored.setStateInformation(stateBlock.getData(), static_cast<int>(stateBlock.getSize()));
    REQUIRE(restored.getCurrentProgram() == 3);

    auto getVal = [&](const char* id) -> float {
        return restored.apvts().getRawParameterValue(id)->load();
    };
    REQUIRE(std::lround(getVal(et5m::plugin::param_ids::midiMode)) == 1);
    REQUIRE(std::lround(getVal(et5m::plugin::param_ids::upperMidiCh)) == 9);
    REQUIRE(std::lround(getVal(et5m::plugin::param_ids::pedalSplitMax)) == 45);
    REQUIRE_THAT(getVal(et5m::plugin::param_ids::hallTone), Catch::Matchers::WithinAbs(0.42f, 0.005f));
    REQUIRE(getVal(et5m::plugin::param_ids::upperTrumpet) > 0.5f);
}

TEST_CASE("ET5M Plugin: Offscreen 1965 GUI instantiation, resize, and screenshot export", "[plugin][gui]") {
    const juce::ScopedJuceInitialiser_GUI guiInit;

    REQUIRE(et5m::plugin::TelemetryDisplay::formatVoiceText(0, 0, -1) == "UP:0  LO:0  PED:--");
    REQUIRE(et5m::plugin::TelemetryDisplay::formatVoiceText(3, 2, 36) == "UP:3  LO:2  PED:C2");
    REQUIRE(et5m::plugin::TelemetryDisplay::formatVoiceText(1, 0, 48) == "UP:1  LO:0  PED:C3");

    et5m::plugin::ET5MAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    proc.setCurrentProgram(0);

    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 64, static_cast<juce::uint8>(100)), 0);
    midi.addEvent(juce::MidiMessage::noteOn(1, 67, static_cast<juce::uint8>(100)), 0);
    midi.addEvent(juce::MidiMessage::noteOn(1, 72, static_cast<juce::uint8>(100)), 0);
    midi.addEvent(juce::MidiMessage::noteOn(2, 52, static_cast<juce::uint8>(100)), 0);
    midi.addEvent(juce::MidiMessage::noteOn(3, 36, static_cast<juce::uint8>(100)), 0);
    juce::AudioBuffer<float> buf(2, 1024);
    proc.processBlock(buf, midi);

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    REQUIRE(editor != nullptr);
    REQUIRE(editor->getWidth() == 920);
    REQUIRE(editor->getHeight() == 620);

    auto snapshot = editor->createComponentSnapshot(editor->getLocalBounds());
    REQUIRE(snapshot.isValid());
    REQUIRE(snapshot.getWidth() == 920);
    REQUIRE(snapshot.getHeight() == 620);

    const juce::File outPng = juce::File::getSpecialLocation(juce::File::tempDirectory)
                                  .getChildFile("et5m_organ_gui_test.png");
    if (outPng.existsAsFile()) {
        outPng.deleteFile();
    }
    {
        juce::FileOutputStream stream(outPng);
        REQUIRE(stream.openedOk());
        juce::PNGImageFormat png;
        REQUIRE(png.writeImageToStream(snapshot, stream));
    }
    REQUIRE(outPng.existsAsFile());
    REQUIRE(outPng.getSize() > 20000);
    REQUIRE(outPng.deleteFile());

    editor->setSize(820, 580);
    REQUIRE(editor->getWidth() == 820);
    REQUIRE(editor->getHeight() == 580);
    auto resizedSnap = editor->createComponentSnapshot(editor->getLocalBounds());
    REQUIRE(resizedSnap.isValid());
    REQUIRE(resizedSnap.getWidth() == 820);
    REQUIRE(resizedSnap.getHeight() == 580);
}
