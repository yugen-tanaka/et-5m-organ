#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

namespace et5m::dsp {

enum class ManualTarget : uint8_t {
    Upper = 0,
    Lower = 1,
    Pedal = 2,
};

struct MidiRoutingConfig {
    bool singleKeyboardSplit{false};
    int upperChannel{1}; // 0 = Omni, 1..16 = Ch, -1 = Off
    int lowerChannel{2};
    int pedalChannel{3};
    int upperOctaveShift{0};
    int lowerOctaveShift{0};
    int pedalOctaveShift{0};
    int pedalSplitTopMidi{47}; // B2
    int splitPointMidi{60};    // C4
    bool pedalOctaveFold{true};
    bool clampToHardwareRange{true};
};

struct RoutedNote {
    ManualTarget manual{ManualTarget::Upper};
    int midiNote{60};
    bool valid{false};
};

class MidiRouter {
public:
    void setConfig(const MidiRoutingConfig& cfg) noexcept { cfg_ = cfg; }
    [[nodiscard]] const MidiRoutingConfig& getConfig() const noexcept { return cfg_; }

    /** Route an incoming MIDI note (channel 1..16, note 0..127) to up to 3 manuals. */
    [[nodiscard]] int routeNote(int channel1To16, int rawMidiNote, std::array<RoutedNote, 3>& outTargets) const noexcept {
        int count = 0;
        if (cfg_.singleKeyboardSplit) {
            if (rawMidiNote <= cfg_.pedalSplitTopMidi) {
                const int n = mapNote(rawMidiNote, cfg_.pedalOctaveShift, 36, 48, cfg_.pedalOctaveFold);
                if (n >= 0) outTargets[static_cast<std::size_t>(count++)] = {ManualTarget::Pedal, n, true};
            } else if (rawMidiNote < cfg_.splitPointMidi) {
                const int n = mapNote(rawMidiNote, cfg_.lowerOctaveShift, 36, 79, false);
                if (n >= 0) outTargets[static_cast<std::size_t>(count++)] = {ManualTarget::Lower, n, true};
            } else {
                const int n = mapNote(rawMidiNote, cfg_.upperOctaveShift, 41, 84, false);
                if (n >= 0) outTargets[static_cast<std::size_t>(count++)] = {ManualTarget::Upper, n, true};
            }
            return count;
        }

        auto chMatches = [&](int cfgCh) noexcept {
            return (cfgCh == 0) || (cfgCh == channel1To16);
        };
        if (chMatches(cfg_.upperChannel)) {
            const int n = mapNote(rawMidiNote, cfg_.upperOctaveShift, 41, 84, false);
            if (n >= 0) outTargets[static_cast<std::size_t>(count++)] = {ManualTarget::Upper, n, true};
        }
        if (chMatches(cfg_.lowerChannel)) {
            const int n = mapNote(rawMidiNote, cfg_.lowerOctaveShift, 36, 79, false);
            if (n >= 0) outTargets[static_cast<std::size_t>(count++)] = {ManualTarget::Lower, n, true};
        }
        if (chMatches(cfg_.pedalChannel)) {
            const int n = mapNote(rawMidiNote, cfg_.pedalOctaveShift, 36, 48, cfg_.pedalOctaveFold);
            if (n >= 0) outTargets[static_cast<std::size_t>(count++)] = {ManualTarget::Pedal, n, true};
        }
        return count;
    }

private:
    [[nodiscard]] int mapNote(int rawMidi, int octShift, int minMidi, int maxMidi, bool foldOctave) const noexcept {
        int n = rawMidi + octShift * 12;
        if (foldOctave) {
            while (n < minMidi) n += 12;
            while (n > maxMidi) n -= 12;
            return std::clamp(n, minMidi, maxMidi);
        }
        if (cfg_.clampToHardwareRange) {
            if (n < minMidi || n > maxMidi) {
                return -1;
            }
        } else {
            while (n < minMidi) n += 12;
            while (n > maxMidi) n -= 12;
        }
        return std::clamp(n, minMidi, maxMidi);
    }

    MidiRoutingConfig cfg_{};
};

} // namespace et5m::dsp
