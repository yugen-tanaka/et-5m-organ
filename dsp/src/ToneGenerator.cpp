#include "et5m/ToneGenerator.hpp"

#include <algorithm>
#include <cmath>
#include <complex>

namespace et5m::dsp {

namespace {

constexpr double kTwoPi = 6.283185307179586476925286766559;
constexpr double kPi = 3.1415926535897932384626433832795;

} // namespace

ToneGenerator::ToneGenerator() : tables_(static_cast<std::size_t>(kNumPitches)) {}

void ToneGenerator::prepare(double sampleRateOs) noexcept {
    sampleRateOs_ = std::max(16000.0, sampleRateOs);
    updateFrequencies();
    rebuildTables();
}

void ToneGenerator::resetPhases() noexcept {
    // Deterministic spread of initial phases avoids artificial DC alignment spike on note 0
    for (int i = 0; i < kNumPitches; ++i) {
        phases_[static_cast<std::size_t>(i)] = std::fmod(static_cast<double>(i) * 0.137, 1.0);
    }
}

void ToneGenerator::setTuning(double a4Hz, bool authentic13Tuning) noexcept {
    const double clampedA4 = std::clamp(a4Hz, 415.0, 466.0);
    const bool changed = (std::abs(clampedA4 - a4Hz_) > 1.0e-9) || (authentic13Tuning != authentic13Tuning_);
    a4Hz_ = clampedA4;
    authentic13Tuning_ = authentic13Tuning;
    if (changed) {
        updateFrequencies();
        rebuildTables();
    }
}

bool ToneGenerator::isThirdChainNote(int midiNote) noexcept {
    const int pc = ((midiNote % 12) + 12) % 12;
    return (pc % 2) != 0;
}

int ToneGenerator::midiToStageIndex(int midiNote) noexcept {
    const int clamped = std::clamp(midiNote, kMinMidi, kMaxMidi);
    const int pc = clamped % 12;
    const int oct = (clamped / 12) - 1; // C2=36 -> oct=2 .. C6=84 -> oct=6
    if ((pc % 2) == 0) {
        // 1/2 chain: [0..5] = C1..C6. C has extra C6 stage ("C only").
        const int idx = (pc == 0) ? (7 - oct) : (6 - oct);
        return std::clamp(idx, 0, 5);
    }
    // 1/3 chain: [6..10] = T1..T5
    // C#(1), D#(3), F(5) come from G#7, A#7, C8 -> T5 at oct=2, T2 at oct=5
    // G(7), A(9), B(11) come from D7, E7, F#7 -> T4 at oct=2, T1 at oct=5
    const int baseOffset = (pc <= 5) ? (6 - oct) : (5 - oct);
    return std::clamp(6 + baseOffset, 6, 10);
}

void ToneGenerator::updateFrequencies() noexcept {
    // Pure just fifth (1/3 divider) offset relative to 12-TET: 1200 * log2(2^(19/12) / 3) = -1.955000865 ct
    const double thirdRatio = std::pow(2.0, 19.0 / 12.0) / 3.0;
    for (int i = 0; i < kNumPitches; ++i) {
        const int midi = kMinMidi + i;
        double f = a4Hz_ * std::pow(2.0, static_cast<double>(midi - 69) / 12.0);
        if (authentic13Tuning_ && isThirdChainNote(midi)) {
            f *= thirdRatio;
        }
        freqsHz_[static_cast<std::size_t>(i)] = f;
        phaseIncs_[static_cast<std::size_t>(i)] = f / sampleRateOs_;
    }
}

void ToneGenerator::buildStageTable(const spice_tables::Stage1DividerOdeParams& p,
                                    double f0Hz,
                                    double sampleRateOs,
                                    std::array<double, kTableSize>& outTable) noexcept {
    const double dOn = p.dOn;
    const double dFly = std::max(dOn + 0.004, p.duty);
    const double vDip = p.vDip;
    const double vPeak = p.vPeak;
    const double kappa = p.kappa;
    const double v0 = p.v0Extrap;
    const double tauFly = p.tauFlyPhi;
    const double vEnd = spice_tables::kStage1VBiasTh + (v0 - spice_tables::kStage1VBiasTh) * std::exp(-kappa * (1.0 - dFly));
    const double dEnter = std::max(0.001, 0.15 * dOn);

    // 1. Sample the 3-phase base relaxation ODE on kTableSize points
    std::array<double, kTableSize> vb{};
    for (std::size_t n = 0; n < kTableSize; ++n) {
        const double phi = static_cast<double>(n) / static_cast<double>(kTableSize);
        if (phi < dEnter) {
            vb[n] = vEnd + (vDip - vEnd) * 0.5 * (1.0 - std::cos(kPi * phi / dEnter));
        } else if (phi < dOn) {
            vb[n] = vDip;
        } else if (phi < dFly) {
            const double u = (phi - dOn) / std::max(dFly - dOn, 1.0e-6);
            vb[n] = vDip + (vPeak - vDip) * 0.5 * (1.0 - std::cos(kPi * u));
        } else {
            const double tDec = phi - dFly;
            vb[n] = spice_tables::kStage1VBiasTh
                  + (v0 - spice_tables::kStage1VBiasTh) * std::exp(-kappa * tDec)
                  + (vPeak - v0) * std::exp(-tDec / tauFly);
        }
    }

    // 2. Bandlimited DFT + exact continuous-time Stage 1 RC output shaping H_out(j*w) = G_out * jw / (jw + wc)
    const double wc = 1.0 / (spice_tables::kStage1RHpTotal * p.cOutFarads);
    const double maxFreq = 0.45 * sampleRateOs;
    const std::size_t maxH = std::min<std::size_t>(
        kTableSize / 2 - 1,
        static_cast<std::size_t>(std::max(1.0, std::floor(maxFreq / std::max(f0Hz, 1.0)))));

    outTable.fill(0.0);
    const double invN = 1.0 / static_cast<double>(kTableSize);

    for (std::size_t h = 1; h <= maxH; ++h) {
        double re = 0.0;
        double im = 0.0;
        const double dTheta = kTwoPi * static_cast<double>(h) * invN;
        for (std::size_t n = 0; n < kTableSize; ++n) {
            const double ang = dTheta * static_cast<double>(n);
            re += vb[n] * std::cos(ang);
            im -= vb[n] * std::sin(ang);
        }
        // Single-sided complex Fourier coefficient (2/N scaling)
        const std::complex<double> xH(2.0 * invN * re, 2.0 * invN * im);
        const double w = kTwoPi * static_cast<double>(h) * f0Hz;
        const std::complex<double> jw(0.0, w);
        const std::complex<double> hOut = spice_tables::kStage1GOut * (jw / (jw + wc));
        const std::complex<double> yH = xH * hOut;

        for (std::size_t n = 0; n < kTableSize; ++n) {
            const double ang = dTheta * static_cast<double>(n);
            outTable[n] += yH.real() * std::cos(ang) - yH.imag() * std::sin(ang);
        }
    }
}

void ToneGenerator::rebuildTables() noexcept {
    for (int i = 0; i < kNumPitches; ++i) {
        const int midi = kMinMidi + i;
        const int stageIdx = midiToStageIndex(midi);
        buildStageTable(spice_tables::kStage1DividerParams[static_cast<std::size_t>(stageIdx)],
                        freqsHz_[static_cast<std::size_t>(i)],
                        sampleRateOs_,
                        tables_[static_cast<std::size_t>(i)]);
    }
}

void ToneGenerator::advanceAll(double vibratoCents) noexcept {
    const double fmRatio = (std::abs(vibratoCents) > 1.0e-9) ? std::pow(2.0, vibratoCents / 1200.0) : 1.0;
    for (int i = 0; i < kNumPitches; ++i) {
        double ph = phases_[static_cast<std::size_t>(i)] + phaseIncs_[static_cast<std::size_t>(i)] * fmRatio;
        ph -= std::floor(ph);
        phases_[static_cast<std::size_t>(i)] = ph;
    }
}

double ToneGenerator::readTableCubic(const std::array<double, kTableSize>& table, double phase) noexcept {
    const double pos = (phase - std::floor(phase)) * static_cast<double>(kTableSize);
    const std::size_t idx1 = static_cast<std::size_t>(pos) & (kTableSize - 1);
    const double frac = pos - std::floor(pos);
    const std::size_t idx0 = (idx1 + kTableSize - 1) & (kTableSize - 1);
    const std::size_t idx2 = (idx1 + 1) & (kTableSize - 1);
    const std::size_t idx3 = (idx1 + 2) & (kTableSize - 1);

    const double y0 = table[idx0];
    const double y1 = table[idx1];
    const double y2 = table[idx2];
    const double y3 = table[idx3];

    // Catmull-Rom cubic interpolation
    const double c0 = y1;
    const double c1 = 0.5 * (y2 - y0);
    const double c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
    const double c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
    return ((c3 * frac + c2) * frac + c1) * frac + c0;
}

double ToneGenerator::samplePitch(int midiNote) const noexcept {
    if (midiNote < kMinMidi || midiNote > kMaxMidi) {
        return 0.0;
    }
    const std::size_t idx = static_cast<std::size_t>(midiNote - kMinMidi);
    return readTableCubic(tables_[idx], phases_[idx]);
}

double ToneGenerator::getPitchHz(int midiNote) const noexcept {
    if (midiNote < kMinMidi || midiNote > kMaxMidi) {
        return 0.0;
    }
    return freqsHz_[static_cast<std::size_t>(midiNote - kMinMidi)];
}

} // namespace et5m::dsp
