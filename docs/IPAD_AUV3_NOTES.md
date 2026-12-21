# iPadOS AUv3 & Standalone Test Sideloading Notes (7-Day Personal Team)

This project configures `ET5MOrgan` to support **AUv3** and **Standalone** on iOS / iPadOS (tested via Xcode 7-day free personal Apple ID provisioning, without App Store distribution).

## 1. Prerequisites on macOS
- Xcode (with iOS SDK installed)
- A physical iPad connected via USB (with Developer Mode enabled under *Settings -> Privacy & Security -> Developer Mode*)
- Personal Apple ID signed into *Xcode -> Settings -> Accounts*

## 2. Generating an Xcode Project for iOS / iPadOS
Run CMake on macOS targeting `iOS` (adjust `CMAKE_OSX_DEPLOYMENT_TARGET` and your Personal Team ID as needed):

```bash
cmake -B build-ios -G Xcode \
  -DCMAKE_SYSTEM_NAME=iOS \
  -DCMAKE_OSX_SYSROOT=iphoneos \
  -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 \
  -DET5M_BUILD_TESTS=OFF \
  -DET5M_ENABLE_AUV3=ON
```

*(You can also use the CMake preset: `cmake --preset ipados-xcode`.)*

Open `build-ios/et-5m-organ.xcodeproj` in Xcode:
1. Select **both** targets: `ET5MOrgan_Standalone` and `ET5MOrgan_AUv3`.
2. In *Signing & Capabilities*, enable **Automatically manage signing**, choose your **Personal Team**, and set unique Bundle Identifiers if prompted (e.g., `com.yourname.et5m` for Standalone and `com.yourname.et5m.AUv3` for the AUv3 app extension — the extension ID **must** have the app bundle ID as its exact prefix).
3. Build & Run `ET5MOrgan_Standalone` onto your iPad. Launching the Standalone host app registers the embedded `.appex` AUv3 plugin with iPadOS (GarageBand, AUM, Cubasis, Logic Pro for iPad, etc.).
4. Under a free personal Apple ID, the provisioning profile expires after **7 days** and can be refreshed anytime by re-running from Xcode.

## 3. UI & AUv3 Design Notes
- **Flexible Resizing**: AUv3 hosts (AUM, Logic Pro, GarageBand) embed the plugin editor at varying aspect ratios and compact sizes. `ET5MAudioProcessorEditor` supports resizing down to `780x540` up to `1360x920`.
- **No WebView / Pure Native C++**: `JUCE_WEB_BROWSER=0` avoids WKWebView entitlement / sandbox overhead in AUv3 extensions.
- **Zero Audio-Thread Allocations & Low Memory**: iPadOS AUv3 extensions run under strict memory limits; `et5m_dsp` uses fixed-size stack/member state with zero heap allocations on the audio thread.
- **MIDI Routing & Touch Usability**: Use Multi-Channel or Single-Keyboard Split routing inside the lower bay card for compact tablet keyboards, plus `CC#11` Expression, `CC#7` Volume, and `CC#64` Knee Lever (Upper sustain only).
