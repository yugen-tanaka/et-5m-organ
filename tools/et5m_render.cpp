#include "et5m/ET5MEngine.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

constexpr double kSampleRate = 48000.0;

void applyFade(std::vector<float>& buf, double fadeMs = 15.0) {
    const std::size_t nFade = std::min(buf.size() / 4, static_cast<std::size_t>(std::llround(fadeMs * 1.0e-3 * kSampleRate)));
    if (nFade == 0) return;
    constexpr double kPi = 3.14159265358979323846;
    for (std::size_t i = 0; i < nFade; ++i) {
        const float w = static_cast<float>(0.5 * (1.0 - std::cos(kPi * static_cast<double>(i) / static_cast<double>(nFade))));
        buf[i] *= w;
        buf[buf.size() - 1 - i] *= w;
    }
}

void writeWav16(const std::filesystem::path& path, const std::vector<float>& samples, double targetPeakDbfs = -3.0) {
    double maxAbs = 0.0;
    for (float s : samples) {
        if (!std::isfinite(s)) {
            throw std::runtime_error("Non-finite sample in " + path.string());
        }
        maxAbs = std::max(maxAbs, static_cast<double>(std::abs(s)));
    }
    const double scale = (maxAbs > 1.0e-12) ? (std::pow(10.0, targetPeakDbfs / 20.0) / maxAbs) : 1.0;

    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    const std::uint32_t dataBytes = static_cast<std::uint32_t>(samples.size() * 2);
    const std::uint32_t riffBytes = 36 + dataBytes;
    const std::uint16_t channels = 1;
    const std::uint32_t sr = static_cast<std::uint32_t>(kSampleRate);
    const std::uint32_t byteRate = sr * channels * 2;
    const std::uint16_t blockAlign = channels * 2;
    const std::uint16_t bitsPerSample = 16;

    auto writeU32 = [&](std::uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
    auto writeU16 = [&](std::uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };

    out.write("RIFF", 4); writeU32(riffBytes);
    out.write("WAVE", 4);
    out.write("fmt ", 4); writeU32(16);
    writeU16(1); writeU16(channels); writeU32(sr); writeU32(byteRate); writeU16(blockAlign); writeU16(bitsPerSample);
    out.write("data", 4); writeU32(dataBytes);

    for (float s : samples) {
        const double clamped = std::clamp(static_cast<double>(s) * scale, -1.0, 1.0);
        const std::int16_t pcm = static_cast<std::int16_t>(std::llround(clamped * 32767.0));
        out.write(reinterpret_cast<const char*>(&pcm), 2);
    }
    std::cout << "Wrote " << path.filename().string() << " (" << samples.size() / kSampleRate << " s, raw_peak=" << maxAbs << ")\n";
}

std::vector<float> renderSegment(et5m::dsp::ET5MEngine& eng,
                                 const et5m::dsp::EngineState& st,
                                 const std::vector<std::pair<et5m::dsp::ManualTarget, int>>& notes,
                                 double holdSec,
                                 double tailSec) {
    eng.setState(st);
    for (const auto& [m, n] : notes) {
        eng.noteOn(m, n);
    }
    const int nHold = static_cast<int>(std::llround(holdSec * kSampleRate));
    const int nTail = static_cast<int>(std::llround(tailSec * kSampleRate));
    std::vector<float> buf(static_cast<std::size_t>(nHold + nTail), 0.0f);
    for (int i = 0; i < nHold; ++i) {
        buf[static_cast<std::size_t>(i)] = static_cast<float>(eng.processSample());
    }
    for (const auto& [m, n] : notes) {
        eng.noteOff(m, n);
    }
    for (int i = 0; i < nTail; ++i) {
        buf[static_cast<std::size_t>(nHold + i)] = static_cast<float>(eng.processSample());
    }
    applyFade(buf, 12.0);
    return buf;
}

void appendWithGap(std::vector<float>& dst, const std::vector<float>& seg, double gapSec = 0.25) {
    dst.insert(dst.end(), seg.begin(), seg.end());
    dst.insert(dst.end(), static_cast<std::size_t>(std::llround(gapSec * kSampleRate)), 0.0f);
}

} // namespace

int main(int argc, char** argv) {
    const std::filesystem::path outDir = (argc > 1) ? argv[1] : "build/cpp_audio";
    et5m::dsp::ET5MEngine eng;
    eng.prepare(kSampleRate);

    // 1. Upper stops showcase (Flute, Diapason, Oboe, Trumpet, Violin, All 5)
    {
        std::vector<float> wav;
        for (int s = 0; s < 6; ++s) {
            eng.reset();
            et5m::dsp::EngineState st;
            st.activeStops.fill(false);
            if (s < 5) {
                st.activeStops[static_cast<std::size_t>(s)] = true;
            } else {
                for (int k = 0; k < 5; ++k) st.activeStops[static_cast<std::size_t>(k)] = true;
            }
            st.manualBalance = 0.85;
            auto seg = renderSegment(eng, st, {{et5m::dsp::ManualTarget::Upper, 60}, {et5m::dsp::ManualTarget::Upper, 64}, {et5m::dsp::ManualTarget::Upper, 67}}, 0.70, 0.15);
            appendWithGap(wav, seg, 0.20);
        }
        writeWav16(outDir / "01_cpp_upper_stops.wav", wav);
    }

    // 2. Lower stops + Pedal Bourdon/Trombone showcase
    {
        std::vector<float> wav;
        for (int s = 5; s <= 7; ++s) {
            eng.reset();
            et5m::dsp::EngineState st;
            st.activeStops.fill(false);
            st.activeStops[static_cast<std::size_t>(s)] = true;
            st.manualBalance = 0.15;
            auto seg = renderSegment(eng, st, {{et5m::dsp::ManualTarget::Lower, 48}, {et5m::dsp::ManualTarget::Lower, 55}, {et5m::dsp::ManualTarget::Lower, 60}}, 0.70, 0.15);
            appendWithGap(wav, seg, 0.20);
        }
        for (int p = 8; p <= 9; ++p) {
            eng.reset();
            et5m::dsp::EngineState st;
            st.activeStops.fill(false);
            st.activeStops[static_cast<std::size_t>(p)] = true;
            auto seg = renderSegment(eng, st, {{et5m::dsp::ManualTarget::Pedal, 36}}, 0.85, 0.20);
            appendWithGap(wav, seg, 0.20);
        }
        writeWav16(outDir / "02_cpp_lower_pedal_stops.wav", wav);
    }

    // 3. Modulations & Effects: Upper Sustain -> Vibrato -> OA91 Tremolo -> Hall Tone Spring Reverb
    {
        std::vector<float> wav;
        // Upper Sustain arpeggio
        {
            eng.reset();
            et5m::dsp::EngineState st;
            st.upperSustain = true;
            st.sustainTimeMs = 880.0;
            st.activeStops[0] = true; // Upper Diapason
            st.activeStops[1] = true; // Upper Flute
            st.manualBalance = 0.75;
            eng.setState(st);
            std::vector<float> seg;
            for (int midi : {60, 64, 67, 72}) {
                eng.noteOn(et5m::dsp::ManualTarget::Upper, midi);
                for (int i = 0; i < 9600; ++i) seg.push_back(static_cast<float>(eng.processSample()));
                eng.noteOff(et5m::dsp::ManualTarget::Upper, midi);
            }
            for (int i = 0; i < 38400; ++i) seg.push_back(static_cast<float>(eng.processSample()));
            applyFade(seg, 12.0);
            appendWithGap(wav, seg, 0.25);
        }
        // Vibrato + Tremolo
        {
            eng.reset();
            et5m::dsp::EngineState st;
            st.vibratoOn = true;
            st.tremoloOn = true;
            st.repeatSpeed = 0.25;
            st.activeStops[1] = true;
            st.manualBalance = 0.85;
            auto seg = renderSegment(eng, st, {{et5m::dsp::ManualTarget::Upper, 67}, {et5m::dsp::ManualTarget::Upper, 71}}, 1.50, 0.20);
            appendWithGap(wav, seg, 0.25);
        }
        // Hall Tone Spring Reverb
        {
            eng.reset();
            et5m::dsp::EngineState st;
            st.hallTone = 0.80;
            st.activeStops[0] = true;
            st.activeStops[1] = true;
            st.manualBalance = 0.80;
            auto seg = renderSegment(eng, st, {{et5m::dsp::ManualTarget::Upper, 60}, {et5m::dsp::ManualTarget::Upper, 64}, {et5m::dsp::ManualTarget::Upper, 67}}, 0.35, 1.40);
            appendWithGap(wav, seg, 0.20);
        }
        writeWav16(outDir / "03_cpp_effects_sustain_reverb.wav", wav);
    }

    // 4. Full 3-manual vintage organ chord + soft-knee headroom showcase
    {
        eng.reset();
        et5m::dsp::EngineState st;
        st.activeStops = {true, true, true, false, false, true, true, false, true, true};
        st.vibratoOn = true;
        st.repeatSpeed = 0.35;
        st.upperSustain = true;
        st.sustainTimeMs = 750.0;
        st.hallTone = 0.50;
        st.manualBalance = 0.55;
        st.expression = 1.0;
        st.pedalVolume = 0.85;
        auto wav = renderSegment(
            eng, st,
            {
                {et5m::dsp::ManualTarget::Pedal, 36},
                {et5m::dsp::ManualTarget::Lower, 48},
                {et5m::dsp::ManualTarget::Lower, 55},
                {et5m::dsp::ManualTarget::Upper, 60},
                {et5m::dsp::ManualTarget::Upper, 64},
                {et5m::dsp::ManualTarget::Upper, 67},
                {et5m::dsp::ManualTarget::Upper, 72},
            },
            1.60, 1.20);
        writeWav16(outDir / "04_cpp_full_3manual_showcase.wav", wav);
    }

    return 0;
}
