# Sony HEIF Editor (`0.1.0`)

[简体中文](README.zh-CN.md)

Open a Sony `.HIF` file directly on an Android 14+ ARM64 phone. This standalone editor works without root or Zygisk and also accepts standard and Ultra HDR JPEGs. It uses an adapted version of [heic-rs](../sony-heif-module/THIRD_PARTY.md) for 10-bit HEVC decoding and OpenGL ES for linear FP16 processing.

## Key Features

1. **True 10-Bit & Linear HDR Floating-Point Pipeline**
   - Decodes Sony `10-bit 4:2:0 / 4:2:2 / 4:2:2 HLG` `.HIF` directly into `RGB16` without 8-bit system truncation, zero-copy cropping single-item previews and embedded `thmb` thumbnails to container `ispe` extents.
   - Adjust exposure, highlights, shadows, white balance, HSL and curves with a linear Display P3 `RGBA16F` working buffer.
2. **60 MP Editing and Tiled JPEG Export**
   - Uses a proxy with a long edge of up to `2560px` for adjustments, and loads `1:1` source-pixel ROIs in the viewport when zoomed beyond `1.55x` on large images.
   - Renders `1024×1024` tiles on the GPU to export an sRGB or Display P3 JPEG copy (with preserved Sony EXIF), or choose Ultra HDR for HDR sources. When the estimated p99.9 gain is below `1.25x`, the export omits the gain map—check the save confirmation for **含 Ultra HDR Gainmap**.
3. **Real-Time HDR Preview & Extensible Tone Mapping**
   - Tap the SDR/HDR switch on an HDR photo and press and hold the image to compare with the original. Depending on device and OS support, the preview tries 10-bit HLG first, then FP16 scRGB, and falls back to SDR.
   - Shape the SDR base with BT.2100, ACES Filmic, AgX, Filmic or a custom tone curve. Import `.cube` 3D LUTs (`GL_TEXTURE_3D`), and copy/paste adjustment recipes between photos without overwriting each shot's crop or rotation.
4. **Lightweight Non-Destructive Edit History (Zero Original Copies)**
   - Stores only a JSON edit timeline and a `240px` thumbnail per photo in app-private storage, supporting undo/redo, arbitrary step jump, and automatic history restoration when reopening photos from the system picker or gallery.

## Building & Installing

Run these commands from the repository root. Check the Android SDK, JDK and Rust paths in [build.ps1](build.ps1) and the NDK linker path in [config.toml](rust/.cargo/config.toml). The Rust build uses `--offline` mode and requires cached dependencies. The full test suite also reads local images from `heic-android-audit/samples/` (not included in a fresh clone; see [sample names and expected dimensions](rust/src/lib.rs)).

```powershell
# 1. Optional: run full Rust codec tests with local samples
cargo test --offline --release --lib --manifest-path .\sony-heif-editor\rust\Cargo.toml

# 2. Build ARM64 debug APK (compiles Rust staticlib + NDK C++ + Gradle JVM tests & APK)
.\sony-heif-editor\build.ps1 -AndroidSdk "<path-to-android-sdk>" -RustToolchain "<path-to-rust-toolchain>"

# Or build a minified release APK (signed if signing.properties or SONY_EDITOR_KEYSTORE_* env vars are set; unsigned otherwise):
.\sony-heif-editor\build.ps1 -Release -AndroidSdk "<path-to-android-sdk>" -RustToolchain "<path-to-rust-toolchain>"

# 3. Install the debug build on a connected Android 14+ ARM64 device
adb install -r .\sony-heif-editor\dist\sony-heif-editor-0.1.0-arm64-debug.apk
```

### Release Signing

To sign release APKs with your own persistent release keystore (instead of producing an unsigned APK), create a gitignored `sony-heif-editor/signing.properties` file:

```properties
storeFile=release-keystore.jks
storePassword=<keystore-password>
keyAlias=<key-alias>
keyPassword=<key-password>
```

Or provide `SONY_EDITOR_KEYSTORE_FILE`, `SONY_EDITOR_KEYSTORE_PASSWORD`, `SONY_EDITOR_KEY_ALIAS`, and `SONY_EDITOR_KEY_PASSWORD` as environment variables. Never commit `*.jks` or `signing.properties` to git.

## License

MIT License — see [LICENSE](LICENSE) and shared vendored decoder notices in [sony-heif-module/THIRD_PARTY.md](../sony-heif-module/THIRD_PARTY.md).
