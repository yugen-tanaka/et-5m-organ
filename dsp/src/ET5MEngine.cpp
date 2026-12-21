#include "et5m/ET5MEngine.hpp"

#include <algorithm>
#include <cmath>

namespace et5m::dsp {

namespace {

// Factory alignment & hardware-measured voicing calibration:
// - LFO rate scaled by 0.65 -> 5.05..8.37 Hz (matches hardware VIBRATO/TREMOLO_RANGE 5.00..8.33 Hz)
// - Upper R3k = 1.1 kOhm (deep saturation sustain plateau + stable keyer headroom)
// - kUpperFactoryTrimGain calibrates keyer AC transconductance (acGainScale) without multiplying physical keyer DC steps
// - Lower & Mixer emitter degeneration trimmers alpha_lo = 0.01, alpha_mix = 0.01 (+16.9 dB/stage)
// - Hardware voicing balance enabled on Upper & Lower manuals to match recorded stop-to-stop RMS balance
constexpr double kHardwareLfoRateScale = 0.65;
constexpr double kUpperFactoryTrimGain = 770.0;
constexpr double kPedalMixTrimGain = 0.054;
constexpr double kLineOutGain = 120.0;
constexpr double kSpeakerFullScaleVolts = 8.0;

} // namespace

void ET5MEngine::prepare(double hostSampleRate) noexcept {
    hostSampleRate_ = std::max(8000.0, hostSampleRate);
    osFactor_ = (hostSampleRate_ < 88200.0) ? 2 : 1;
    sampleRateOs_ = hostSampleRate_ * static_cast<double>(osFactor_);

    toneGen_.prepare(sampleRateOs_);
    vibratoLfo_.prepare(sampleRateOs_, kHardwareLfoRateScale);
    upper_.prepare(sampleRateOs_, true, 1100.0, kUpperFactoryTrimGain, true);
    lowerAndMixer_.prepare(sampleRateOs_, 100000.0, 0.01, 0.01, true);
    pedal_.prepare((osFactor_ == 2) ? hostSampleRate_ : (0.5 * sampleRateOs_), 250000.0, true);
    reverb_.prepare(sampleRateOs_, false);
    mainAmp_.prepare(sampleRateOs_, 20000.0, false);

    // Two schematic AC-coupling HPF stages prior to CdS Expression (et-5m_main-amp_1.png):
    // C_in = 0.01 uF / 500 kOhm and C_c1 = 0.05 uF / (250k || 166.7k = 100 kOhm), both fc = 31.83 Hz
    const double wc = 1.0 / (0.01e-6 * 500.0e3);
    const double kWarp = 2.0 * sampleRateOs_;
    acHpfB0_ = kWarp / (kWarp + wc);
    acHpfB1_ = -acHpfB0_;
    acHpfA1_ = (wc - kWarp) / (kWarp + wc);

    masterSmoothAlpha_ = 1.0 - std::exp(-1.0 / (0.010 * sampleRateOs_));

    pedalUpsampler_.reset();
    outputDecimator_.reset();
    pedalOsPrev_ = 0.0;
    pedalOsCurr_ = 0.0;
    pedalTickPhase_ = 0;

    setState(state_);
    reset();
}

void ET5MEngine::reset() noexcept {
    toneGen_.resetPhases();
    vibratoLfo_.reset();
    upper_.reset();
    lowerAndMixer_.reset();
    pedal_.reset();
    reverb_.reset();
    mainAmp_.reset();
    pedalUpsampler_.reset();
    outputDecimator_.reset();
    pedalOsPrev_ = 0.0;
    pedalOsCurr_ = 0.0;
    pedalTickPhase_ = 0;
    acHpf1X1_ = 0.0;
    acHpf1Y1_ = 0.0;
    acHpf2X1_ = 0.0;
    acHpf2Y1_ = 0.0;
    smoothedMasterVol_ = state_.masterVolume;
    upperCounts_.fill(0);
    lowerCounts_.fill(0);
    pedalCounts_.fill(0);
    lastRms_ = 0.0;
}

void ET5MEngine::setState(const EngineState& state) noexcept {
    state_ = state;

    toneGen_.setTuning(state.a4Hz, state.authentic13Tuning);

    upper_.setStops(
        state.activeStops[2], // Violin
        state.activeStops[0], // Diapason
        state.activeStops[3], // Oboe
        state.activeStops[4], // Trumpet
        state.activeStops[1]  // Flute
    );
    const bool upperSusOn = state.upperSustain || state.kneeSustain;
    const double wiper = std::clamp((state.sustainTimeMs - 80.0) / (900.0 - 80.0), 0.05, 0.99);
    upper_.setSustain(upperSusOn, wiper);

    lowerAndMixer_.setStops(
        state.activeStops[6], // Cello
        state.activeStops[7], // Horn
        state.activeStops[5]  // Diapason
    );
    lowerAndMixer_.setManualBalance(state.manualBalance);
    lowerAndMixer_.setTremoloEnabled(state.tremoloOn);

    pedal_.setStops(state.activeStops[8], state.activeStops[9]);
    pedal_.setSustain(state.pedalSustain, 0.12);
    pedal_.setVolume(state.pedalVolume);

    vibratoLfo_.setSpeedNormalized(state.repeatSpeed);
    reverb_.setHallTone(state.hallTone);
    mainAmp_.setExpressionNormalized(state.expression);
}

void ET5MEngine::noteOn(ManualTarget manual, int midiNote) noexcept {
    switch (manual) {
        case ManualTarget::Upper: {
            const int idx = midiNote - UpperManual::kFirstMidi;
            if (idx >= 0 && idx < UpperManual::kNumKeys) {
                if (upperCounts_[static_cast<std::size_t>(idx)] < 255) {
                    ++upperCounts_[static_cast<std::size_t>(idx)];
                }
                upper_.setKeyState(midiNote, true);
            }
            break;
        }
        case ManualTarget::Lower: {
            const int idx = midiNote - LowerManualAndMixer::kFirstMidi;
            if (idx >= 0 && idx < LowerManualAndMixer::kNumKeys) {
                if (lowerCounts_[static_cast<std::size_t>(idx)] < 255) {
                    ++lowerCounts_[static_cast<std::size_t>(idx)];
                }
                lowerAndMixer_.setKeyState(midiNote, true);
            }
            break;
        }
        case ManualTarget::Pedal: {
            const int idx = midiNote - PedalManual::kFirstMidi;
            if (idx >= 0 && idx < PedalManual::kNumKeys) {
                if (pedalCounts_[static_cast<std::size_t>(idx)] < 255) {
                    ++pedalCounts_[static_cast<std::size_t>(idx)];
                }
                pedal_.setKeyState(midiNote, true);
            }
            break;
        }
    }
}

void ET5MEngine::noteOff(ManualTarget manual, int midiNote) noexcept {
    switch (manual) {
        case ManualTarget::Upper: {
            const int idx = midiNote - UpperManual::kFirstMidi;
            if (idx >= 0 && idx < UpperManual::kNumKeys) {
                auto& cnt = upperCounts_[static_cast<std::size_t>(idx)];
                if (cnt > 0) --cnt;
                if (cnt == 0) upper_.setKeyState(midiNote, false);
            }
            break;
        }
        case ManualTarget::Lower: {
            const int idx = midiNote - LowerManualAndMixer::kFirstMidi;
            if (idx >= 0 && idx < LowerManualAndMixer::kNumKeys) {
                auto& cnt = lowerCounts_[static_cast<std::size_t>(idx)];
                if (cnt > 0) --cnt;
                if (cnt == 0) lowerAndMixer_.setKeyState(midiNote, false);
            }
            break;
        }
        case ManualTarget::Pedal: {
            const int idx = midiNote - PedalManual::kFirstMidi;
            if (idx >= 0 && idx < PedalManual::kNumKeys) {
                auto& cnt = pedalCounts_[static_cast<std::size_t>(idx)];
                if (cnt > 0) --cnt;
                if (cnt == 0) pedal_.setKeyState(midiNote, false);
            }
            break;
        }
    }
}

void ET5MEngine::allNotesOff() noexcept {
    upperCounts_.fill(0);
    lowerCounts_.fill(0);
    pedalCounts_.fill(0);
    upper_.releaseAllKeys();
    lowerAndMixer_.releaseAllKeys();
    pedal_.releaseAllKeys();
}

bool ET5MEngine::isKeyActive(ManualTarget manual, int midiNote) const noexcept {
    switch (manual) {
        case ManualTarget::Upper: {
            const int idx = midiNote - UpperManual::kFirstMidi;
            return (idx >= 0 && idx < UpperManual::kNumKeys) && (upperCounts_[static_cast<std::size_t>(idx)] > 0);
        }
        case ManualTarget::Lower: {
            const int idx = midiNote - LowerManualAndMixer::kFirstMidi;
            return (idx >= 0 && idx < LowerManualAndMixer::kNumKeys) && (lowerCounts_[static_cast<std::size_t>(idx)] > 0);
        }
        case ManualTarget::Pedal: {
            const int idx = midiNote - PedalManual::kFirstMidi;
            return (idx >= 0 && idx < PedalManual::kNumKeys) && (pedalCounts_[static_cast<std::size_t>(idx)] > 0);
        }
    }
    return false;
}

double ET5MEngine::stepOversampledCore() noexcept {
    // 1. Vibrato LFO (2000 Hz Backward-Euler MNA -> interpolated to fs_os)
    double vibVolts = 0.0;
    double fmCents = 0.0;
    vibratoLfo_.processSample(state_.vibratoOn, vibVolts, fmCents);

    // 2. Stage 1 Tone Generator (49 pitches)
    toneGen_.advanceAll(fmCents);

    // 3. Stage 2 Upper Manual (44-key sustain + R.MIX + 5 Upper filters + CB Preamp)
    const double upperVoc = upper_.processSample(toneGen_);

    // 4. Stage 3 Lower Manual + Stage 5 OA91x4 Tremolo + 50K Balance + Mixer Amp
    const double mixOut = lowerAndMixer_.processSample(toneGen_, upperVoc, vibVolts);

    // 5. Stage 4 Pedal Manual (runs at 0.5 * fs_os, interpolated to fs_os)
    double pedOut = 0.0;
    if (pedalTickPhase_ == 0) {
        const double pedNew = pedal_.processSample(toneGen_);
        pedalUpsampler_.processUpsample(pedNew, pedalOsPrev_, pedalOsCurr_);
        pedOut = pedalOsPrev_;
        pedalTickPhase_ = 1;
    } else {
        pedOut = pedalOsCurr_;
        pedalTickPhase_ = 0;
    }

    // 6. Preamp summing bus -> Stage 5 6BM8 Spring Reverb & Hall Tone
    const double organSum = mixOut + pedOut * kPedalMixTrimGain;
    const double revSum = reverb_.processSample(organSum);

    // 7. Pure linear 1965 Class-A direct output stage (two schematic AC-coupling stages + optical CdS expression)
    //    or reserved TubeMainAmp path when explicitly enabled in EngineState.
    auto processDirectOutput = [&](double inSum, double expGain) noexcept -> double {
        // Two schematic AC-coupling stages from et-5m_main-amp_1.png prior to CdS Expression:
        // C_in = 0.01 uF / 500 kOhm (31.83 Hz) and C_c1 = 0.05 uF / (250k || 166.7k = 100 kOhm) (31.83 Hz)
        const double ac1 = acHpfB0_ * inSum + acHpfB1_ * acHpf1X1_ - acHpfA1_ * acHpf1Y1_;
        acHpf1X1_ = inSum;
        acHpf1Y1_ = ac1;
        const double ac2 = acHpfB0_ * ac1 + acHpfB1_ * acHpf2X1_ - acHpfA1_ * acHpf2Y1_;
        acHpf2X1_ = ac1;
        acHpf2Y1_ = ac2;
        return ac2 * expGain * kLineOutGain;
    };

    double outNorm = 0.0;
    const double wet = std::clamp(state_.cabinetMix, 0.0, 1.0);
    if (state_.tubeAmpBypass || wet <= 1.0e-6) {
        mainAmp_.stepExpressionLagOnly();
        const double rCds = mainAmp_.getCurrentRCdsOhms();
        const double expGain = 166667.0 / (166667.0 + rCds);
        outNorm = processDirectOutput(revSum, expGain);
    } else {
        const double spkVolts = mainAmp_.processSample(revSum * state_.tubeDrive);
        const double cabVolts = processCabinetHook(spkVolts);
        const double ampNorm = std::tanh(cabVolts / kSpeakerFullScaleVolts);
        if (wet >= 1.0 - 1.0e-6) {
            outNorm = ampNorm;
        } else {
            const double rCds = mainAmp_.getCurrentRCdsOhms();
            const double expGain = 166667.0 / (166667.0 + rCds);
            const double directNorm = processDirectOutput(revSum, expGain);
            outNorm = (1.0 - wet) * directNorm + wet * ampNorm;
        }
    }

    smoothedMasterVol_ += masterSmoothAlpha_ * (state_.masterVolume - smoothedMasterVol_);
    return outNorm * smoothedMasterVol_;
}

double ET5MEngine::processSample() noexcept {
    if (osFactor_ == 1) {
        return stepOversampledCore();
    }
    const double y0 = stepOversampledCore();
    const double y1 = stepOversampledCore();
    return outputDecimator_.processDecimate(y0, y1);
}

void ET5MEngine::processBlock(float* left, float* right, int numSamples) noexcept {
    if (numSamples <= 0) {
        return;
    }
    double sumSq = 0.0;
    for (int i = 0; i < numSamples; ++i) {
        const double s = processSample();
        const float sf = static_cast<float>(s);
        if (left != nullptr) left[i] = sf;
        if (right != nullptr) right[i] = sf;
        sumSq += s * s;
    }
    lastRms_ = std::sqrt(sumSq / static_cast<double>(numSamples));
}

} // namespace et5m::dsp
