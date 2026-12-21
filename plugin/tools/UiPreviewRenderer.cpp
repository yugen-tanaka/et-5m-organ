#include "../src/PluginEditor.hpp"
#include "../src/PluginProcessor.hpp"

#include <juce_graphics/juce_graphics.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <cstdlib>
#include <iostream>
#include <memory>

int main(int argc, char** argv) {
    const juce::String outPath = (argc >= 2) ? juce::String(argv[1]) : juce::String("et5m_ui_preview.png");
    const juce::ScopedJuceInitialiser_GUI guiInit;

    et5m::plugin::ET5MAudioProcessor proc;
    proc.prepareToPlay(48000.0, 512);
    proc.setCurrentProgram(0); // 01. Full 1965 Console

    // Trigger a live chord so telemetry meter & voice indicators illuminate cleanly
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 64, static_cast<juce::uint8>(100)), 0);
    midi.addEvent(juce::MidiMessage::noteOn(1, 67, static_cast<juce::uint8>(100)), 0);
    midi.addEvent(juce::MidiMessage::noteOn(1, 72, static_cast<juce::uint8>(100)), 0);
    midi.addEvent(juce::MidiMessage::noteOn(2, 52, static_cast<juce::uint8>(100)), 0);
    midi.addEvent(juce::MidiMessage::noteOn(3, 36, static_cast<juce::uint8>(100)), 0);
    juce::AudioBuffer<float> buf(2, 1024);
    proc.processBlock(buf, midi);

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    if (!editor) {
        std::cerr << "Failed to create editor\n";
        return EXIT_FAILURE;
    }

    const int w = editor->getWidth();
    const int h = editor->getHeight();
    juce::Image img(juce::Image::ARGB, w * 2, h * 2, true);
    {
        juce::Graphics g(img);
        g.addTransform(juce::AffineTransform::scale(2.0f));
        editor->paintEntireComponent(g, true);
    }

    juce::File outFile = juce::File::getCurrentWorkingDirectory().getChildFile(outPath);
    outFile.getParentDirectory().createDirectory();
    if (outFile.existsAsFile()) {
        outFile.deleteFile();
    }
    juce::FileOutputStream stream(outFile);
    if (!stream.openedOk()) {
        std::cerr << "Failed to open output PNG path: " << outFile.getFullPathName() << "\n";
        return EXIT_FAILURE;
    }
    juce::PNGImageFormat png;
    if (!png.writeImageToStream(img, stream)) {
        std::cerr << "Failed to encode PNG\n";
        return EXIT_FAILURE;
    }
    std::cout << "Rendered UI preview (" << w * 2 << "x" << h * 2 << "): " << outFile.getFullPathName() << "\n";
    return EXIT_SUCCESS;
}
