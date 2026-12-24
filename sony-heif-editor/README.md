# Sony HEIF Editor (`0.1.0`)

[简体中文](README.zh-CN.md)

A standalone Android (API 34+ / ARM64) photo editor built on this repository's pure-Rust 10-bit HEVC software decoder (`heic-rs`) and an **OpenGL ES 3.2 linear FP16 (`RGBA16F`) GPU pipeline**. No root or Zygisk module is required to open and edit Sony `.HIF` photos (including 60MP 3×3 grids, HLG, and single-item CTB-padded previews) as well as 8-bit / Ultra HDR JPEGs.

## Key Features

1. **True 10-Bit & Linear HDR Floating-Point Pipeline**
   - Decodes Sony `10-bit 4:2:0 / 4:2:2 / 4:2:2 HLG` `.HIF` directly into `RGB16` without 8-bit system truncation, zero-copy cropping single-item previews and embedded `thmb` thumbnails to container `ispe` extents.
   - Runs all color adjustments (exposure, highlights/shadows, white balance, HSL, tone curves) in **Linear Display P3 `RGBA16F`**, preserving 2–4 stops of HLG highlight headroom.
2. **Smooth 60MP Editing + Tiled Lossless-Pipeline Export**
   - **Two-tier proxy rendering**: generates a `2560px` linear `RGBA16F` proxy texture for 60–120fps interaction, automatically loading `1:1` source-pixel ROIs when zoomed beyond `1.55x`.
   - **Tiled offscreen export**: renders `1024×1024` tiles on the GPU to prevent OOM, exporting **Ultra HDR JPEG (Display P3 base + Gainmap + preserved Sony EXIF)**, Display P3 SDR JPEG, or sRGB JPEG.
3. **Real-Time HDR Preview & Extensible Tone Mapping**
   - Android 14+ `RGBA16F` + `DATASPACE_SCRGB_LINEAR` live HDR viewport with one-tap HDR/SDR toggle and press-and-hold before/after comparison.
   - Switchable tone-mapping curves (`BT.2100 C1` / `AgX` / `Filmic`) and `.cube` 3D LUT (`GL_TEXTURE_3D`) import.
4. **Lightweight Non-Destructive Edit History (Zero Original Copies)**
   - Stores only a JSON edit timeline and a `240px` thumbnail per photo in app-private storage, supporting undo/redo, arbitrary step jump, and automatic history restoration when reopening photos from the system picker or gallery.

## Building & Installing

```powershell
# 1. Run Rust codec unit tests (including 60MP & single-item CTB-cropped HIF samples)
cargo test --offline --release --lib --manifest-path .\sony-heif-editor\rust\Cargo.toml

# 2. Build ARM64 APK (compiles Rust staticlib + NDK C++ + Gradle JVM tests & APK)
.\sony-heif-editor\build.ps1 -AndroidSdk "<path-to-android-sdk>" -RustToolchain "<path-to-rust-toolchain>"
# Or build a minified release APK:
.\sony-heif-editor\build.ps1 -Release -AndroidSdk "<path-to-android-sdk>" -RustToolchain "<path-to-rust-toolchain>"

# 3. Install on an Android 14+ ARM64 device
adb install -r .\sony-heif-editor\dist\sony-heif-editor-0.1.0-arm64-debug.apk
```

## License

MIT License — see [LICENSE](LICENSE) and shared vendored decoder notices in [sony-heif-module/THIRD_PARTY.md](../sony-heif-module/THIRD_PARTY.md).
