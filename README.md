<p align="center">
  <img src="assets/icon_256.png" width="128" height="128" alt="ET-5M Organ Icon">
</p>

<h1 align="center">ET-5M Organ</h1>
<p align="center">
  <strong>Retro Home Organ Collection #2</strong> by <strong>Yuguen Organ (ゆうげんオルガン)</strong><br>
  1965 Transistor/Tube Hybrid Electronic Organ &mdash; White-Box Circuit Physical Model<br>
  VST3 / macOS AudioUnit (AU) / AUv3 / Standalone
</p>
<p align="center">
  <img src="https://img.shields.io/badge/Windows-x64-0078D6?style=flat-square&logo=data%3Aimage%2Fsvg%2Bxml%3Bbase64%2CPHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCAyNCAyNCIgZmlsbD0id2hpdGUiPjxwYXRoIGQ9Ik0wIDMuNDQ5TDkuNzUgMi4xdjkuNDUxSDBtMTAuOTQ5LTkuNjAyTDI0IDB2MTEuNEgxMC45NDlNMCAxMi42aDkuNzV2OS40NTFMMCAyMC42OTlNMTAuOTQ5IDEyLjZIMjRWMjRsLTEyLjktMS44MDEiLz48L3N2Zz4%3D" alt="Windows x64">
  <img src="https://img.shields.io/badge/macOS-Universal-000000?style=flat-square&logo=apple&logoColor=white" alt="macOS Universal">
  <img src="https://img.shields.io/badge/Linux-x64-FCC624?style=flat-square&logo=linux&logoColor=black" alt="Linux x64">
  <a href="docs/IPAD_AUV3_NOTES.md"><img src="https://img.shields.io/badge/iPadOS-AUv3%20(Xcode)-333333?style=flat-square&logo=apple&logoColor=white" alt="iPadOS AUv3 (Xcode)"></a>
</p>
<p align="center">
  <img src="https://img.shields.io/badge/Formats-VST3%20%7C%20AU%20%7C%20AUv3%20%7C%20Standalone-B31D16?style=flat-square" alt="Formats: VST3 | AU | AUv3 | Standalone">
  <img src="https://img.shields.io/badge/Version-v0.3.0-D6980C?style=flat-square" alt="Version v0.3.0">
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-GNU%20AGPLv3-562412?style=flat-square" alt="License: GNU AGPLv3"></a>
</p>

<p align="center">
  <img src="assets/gui_screenshot.png" alt="ET-5M Organ GUI">
</p>

---

## Overview / 概要

**ET-5M Organ** (`v0.3.0`) is the second instrument in the **Retro Home Organ Collection** developed by **Yuguen Organ (ゆうげんオルガン)**.
Version `v0.3.0` is a complete **white-box, SPICE-verified physical circuit modeling rewrite** in pure, zero-allocation C++20 DSP (`dsp/`) wrapped in `JUCE 8.0.18-security`. Every stage is derived directly from primary schematic analysis and verified against circuit simulations: Hartley-coupled blocking-oscillator tone generators, 44-key Upper `2SB170` keyers with `CompanionMna` formant filter networks and an `OA91` sustain ODE, 44-key Lower passive N-key chord loading with `OA91×4` diode-bridge tremolo, a `50 kΩ` floating manual balance network, a `2SB170A` mixer amp, a 13-key polyphonic pedalboard with `5/6 + 1/6` quint harmonic coupling and emitter-bus voice ducking, a `2SB135` RC-ladder LFO tuned to `5.0–8.3 Hz`, a `6BM8` triode/pentode **Hall Tone** spring reverb, optical `CdS` expression response, 2x EMQF half-band oversampling, and a pure linear 1965 Class-A preamp direct output.

**ET-5M Organ**（`v0.3.0`）は、ゆうげんオルガンによる **Retro Home Organ Collection** 第2弾です。
`v0.3.0` では、従来のアルファ版から完全刷新し、**SPICE 検証済みのホワイトボックス物理回路モデル** をアロケーションフリーの純粋な C++20 DSP コア（`dsp/`）としてゼロから再構築しました（`JUCE 8.0.18-security` / VST3・AU・AUv3・Standalone）。ハートレー結合ブロッキング発振器、アッパー 44鍵 `2SB170` キーヤ＋MNA フォルマントフィルタ網＋`OA91` サスティン ODE、ロワー 44鍵パッシブ負荷＋`OA91×4` ダイオードブリッジ式トレモロ＋`50 kΩ` フローティング・マニュアルバランス＋`2SB170A` ミキサーアンプ、13鍵ポリフォニック・ペダル（`5/6 + 1/6` 五度結合・エミッタバス・ボイスダッキング）、`5.0–8.3 Hz` 調整済み `2SB135` RC ラダー LFO、`6BM8` 三極管/五極管ドライバによる **Hall Tone** スプリングリバーブ、`CdS` 光学式エクスプレッション、2倍オーバーサンプリング（EMQF ハーフバンドフィルタ）、および 1965年製 Class-A プリアンプの純粋なリニアダイレクト出力をリアルタイム演算で再現しています。

> [!NOTE]
> Compared with earlier alpha releases (`v0.2.0-alpha`), unmeasured heuristic **Tube Amp**, **Cabinet**, and **A4 Tuning** controls have been intentionally removed pending acoustic speaker/cabinet measurements, so the plugin delivers the uncolored linear Class-A preamp output directly. The former `KNEE LEVER` console tablet has also been removed to match hardware: MIDI **`CC#64`** now drives the Upper-only knee lever directly without toggling `UPPER SUST` or affecting the Pedalboard.

---

## Key Features / 主な機能

- **White-Box 3-Manual Architecture (44 / 44 / 13 Keys)**
  - **Upper Manual (44 keys, `F2–C6`, MIDI `41–84`)**: 5 stop tablets (`DIAPASON`, `FLUTE`, `VIOLIN`, `OBOE`, `TRUMPET`) + `UPPER SUST`, modeled with `2SB170` saturated-BJT exponential keyers, `OA91` sustain ODE, and coupled `CompanionMna` formant filters
  - **Lower Manual (44 keys, `C2–G5`, MIDI `36–79`)**: 3 stop tablets (`DIAPASON`, `CELLO`, `HORN`) with dynamic N-key passive bus loading + `MANUAL BAL` (`50 kΩ` floating balance network)
  - **Pedalboard (13 keys, `C2–C3`, MIDI `36–48`)**: 2 stop tablets (`BOURDON`, `TROMBONE`), authentic **13-circuit polyphonic pedalboard** with `5/6 + 1/6` quint harmonic coupling, emitter-bus voice ducking, `PED SUST`, and `PEDAL VOL`
- **Modulation, Reverb & Console Controls**
  - Upper-only `OA91×4` diode-bridge **`TREMOLO`** and master-oscillator **`VIBRATO`** driven by the `2SB135` RC-ladder LFO via shared **`REPEAT SPD`** (`5.0–8.3 Hz`)
  - **`HALL TONE`** built-in spring reverb (`6BM8` triode/pentode driver + dispersive spring tank with calibrated electromechanical tank loss and smoothed mix)
  - **`PED SUST`**, **`UPPER SUST`**, and **`SUST TIME`** (`80–900 ms`)
  - Optical `CdS` **`EXPRESSION`** response, **`MASTER VOL`**, and host-automatable **`Authentic 1/3 Fifth`** (`-1.955 ct` just-fifth) calibration
  - 2x EMQF polyphase half-band oversampling (automatically `1x` at host rates ≥ `88.2 kHz`) and pure linear 1965 Class-A direct output
- **5 Factory Registration Presets**
  - `01. Full 1965 Console`
  - `02. Mellow Flute & Diapason`
  - `03. Strings & Oboe Vibrato`
  - `04. Brassy Trumpet & Horn`
  - `05. Ballad Sustain & Hall`
- **Flexible MIDI Routing & Single Output Bus**
  - **`Multi-Ch`** mode (`UPPER`, `LOWER`, `PEDAL` independently assignable to `Omni / Ch 1..16 / Off`) and Single-Keyboard **`Split`** mode (`Ped Top` & `Split`)
  - Per-manual octave shifts (`-2..+2`), per-manual MIDI activity indicators, **`Fold Pedal Octave`**, **`Clamp Hardware Range`**, stuck-note protection on live channel changes
  - **`CC#11`** Expression, **`CC#7`** Volume, **`CC#64`** Knee Lever (**Upper sustain only**), and **`CC#120/123`** Panic
  - Clean single **Mono / Stereo** output bus (`Output`)
- **Pure C++20 DSP Core (`dsp/`)**
  - Zero JUCE dependencies and zero audio-thread heap allocations, suitable for standalone embedding or offline rendering (`tools/et5m_render.cpp`)

---

## Download & Installation / ダウンロードと導入方法

Pre-built binaries are published on the [GitHub Releases](../../releases) page (`.zip` archives for **Windows x64**, **macOS Universal `arm64+x86_64`**, and **Linux x64**).

### Windows (x64)
- **VST3**: Copy `ET-5M Organ.vst3` into `C:\Program Files\Common Files\VST3\`
- **Standalone**: Run `ET-5M Organ.exe` directly from any folder
- **Audio Driver Note**: The Standalone app uses **Windows Audio (WASAPI Shared / Exclusive / Low Latency)** and **DirectSound** (proprietary ASIO drivers are not bundled; `JUCE_ASIO=0`). To use an ASIO audio interface directly, load `ET-5M Organ.vst3` inside an ASIO-compatible DAW or VST3 host.

### macOS (Apple Silicon + Intel Universal)
- **VST3**: Copy `ET-5M Organ.vst3` to `/Library/Audio/Plug-Ins/VST3/`
- **AudioUnit (AU)**: Copy `ET-5M Organ.component` to `/Library/Audio/Plug-Ins/Components/`
- **Standalone / macOS AUv3**: Copy `ET-5M Organ.app` to `/Applications/` (the app bundle also contains the macOS AUv3 extension; launch the app once to register it with AUv3 hosts)

> [!IMPORTANT]
> **macOS Gatekeeper Notice (Unsigned Builds)**
> Because release builds are not Apple-notarized, macOS may show a *"cannot be opened / damaged"* warning on first launch. After copying the files, clear the quarantine attribute in Terminal:
> ```bash
> xattr -cr "/Library/Audio/Plug-Ins/VST3/ET-5M Organ.vst3"
> xattr -cr "/Library/Audio/Plug-Ins/Components/ET-5M Organ.component"
> xattr -cr "/Applications/ET-5M Organ.app"
> ```
> When upgrading an AudioUnit in Logic Pro, run **Settings > Plug-in Manager > Reset & Rescan Selection** if channel configuration caches from older builds persist.

### Linux (x64)
- **VST3**: Copy `ET-5M Organ.vst3` to `~/.vst3/`
- **Standalone**: Make `ET-5M Organ` executable (`chmod +x "ET-5M Organ"`) and run it

### iPadOS (AUv3 / Standalone)
- This app is **not** distributed on the App Store. See [docs/IPAD_AUV3_NOTES.md](docs/IPAD_AUV3_NOTES.md) for instructions on building and sideloading the AUv3 and Standalone targets from source using Xcode and a personal Apple ID.

---

## Build from Source / ソースからのビルド

Requirements: CMake &ge; 3.22, a C++20 compiler, Git, and internet access (to fetch `JUCE 8.0.18-security` and `Catch2 v3.7.1` via `FetchContent`).

```bash
# Configure & Build (Release VST3 / AU / AUv3 / Standalone / Catch2 Tests)
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel

# Run all 12 Catch2 DSP & Plugin unit tests
ctest --test-dir build --output-on-failure -V
```

*(On Linux, pass `-G Ninja` if using Ninja and prefix `ctest` with `xvfb-run -a` in headless environments. On macOS Universal builds, add `-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" -DCMAKE_OSX_DEPLOYMENT_TARGET=12.0 -DET5M_ENABLE_AUV3=ON`. On Windows MSVC, pass `-A x64` and `-C Release` to `ctest` / `--config Release` to `cmake --build`.)*

You can also use the included presets in `CMakePresets.json`: `linux-release`, `macos-xcode`, `ipados-xcode`, and `windows-msvc`.

---

## Reference / 回路図の出典

- The circuit models in this project are derived from schematics published in *Denshi Gakki to Denki Gakki no Subete* (`電子楽器と電気楽器のすべて`), Seibundo Shinkosha, Tokyo, 1966 (CiNii Books NCID: [BA31698350](https://ci.nii.ac.jp/ncid/BA31698350)).
- 本プロジェクトの物理回路モデルは、以下の文献に掲載された回路図を出典としています：誠文堂新光社『電子楽器と電気楽器のすべて』誠文堂新光社、1966年（CiNii Books NCID: [BA31698350](https://ci.nii.ac.jp/ncid/BA31698350)）。

---

## License & Disclaimer / ライセンス・免責事項

- **License**: Released under the **GNU Affero General Public License v3.0 (AGPLv3)** (see [LICENSE](LICENSE)). Pre-built binaries combine AGPLv3 code (this project and [JUCE 8.0.18-security](https://github.com/juce-framework/JUCE/tree/8.0.18-security)) with permissive third-party components, including the bundled Steinberg VST 3 SDK 3.8.0 (MIT License).
- **Third-Party Licenses & Notices**: See [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md) and [LICENSES/Apache-2.0.txt](LICENSES/Apache-2.0.txt) for full license texts and attributions of JUCE 8.0.18-security and its bundled dependencies. Optional GPLv3 SDKs (**Avid AAX SDK** and **Steinberg ASIO SDK**) are **not** built or linked (`JUCE_ASIO=0`, no `AAX` target). `LV2` is also excluded from `FORMATS`.
- **Corresponding Source**: Full source code for this repository is available at <https://github.com/yugen-tanaka/et-5m-organ> (matching release tags), and the exact JUCE 8.0.18-security source is available at <https://github.com/juce-framework/JUCE/tree/8.0.18-security>.
- **Trademarks**: VST is a trademark of Steinberg Media Technologies GmbH, registered in Europe and other countries. Audio Units, macOS, and iPadOS are trademarks of Apple Inc., registered in the U.S. and other countries and regions.
- **Disclaimer**: *ET-5M Organ* is an independent software modeling project created by **Yuguen Organ (ゆうげんオルガン)**. It is not affiliated with, endorsed by, or sponsored by any hardware musical instrument manufacturer. All stop names refer to traditional electronic organ registration terminology.
