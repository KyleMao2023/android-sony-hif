# Sony HEIF Entry (`0.2.3`)

[简体中文](README.zh-CN.md)

A Zygisk module (API v4+, ARM64) that provides software decoding for Sony `.HIF` (`heix + SHIF`) photos—including **10-bit 4:2:0, 4:2:2, and 4:2:2 HLG** with **Display P3 wide gamut** and **optional Android 14+ Ultra HDR Gainmap injection**—by intercepting `libhwui.so` in Gallery, WeChat, and Creators' App.

## Tested Environment

- **Device**: Xiaomi 14 Pro (`ARM64`)
- **OS**: Android 16 / HyperOS 3.0.308
- **Root Framework**: KernelSU + Zygisk Next
- **Verified Apps**: Xiaomi Gallery (`com.miui.gallery`), WeChat (`com.tencent.mm`), Sony Creators' App (`jp.co.sony.ips.portalapp`)

## How It Works

1. **PLT Hooks**: In the main process of target apps, installs a mandatory PLT hook on `libhwui.so`'s `createHeifDecoder()`, plus an **optional** Android 14+ (API 34+) PLT hook on `SkAndroidCodec::getGainmapAndroidCodec` when all required `libhwui.so` Skia symbols resolve via `dlsym` (silently degrading to Display P3 SDR otherwise). No `/system` files, properties, SELinux rules, or target APKs are modified.
2. **Staged `ftyp` Probing**: Reads the 8-byte ISO BMFF box header first and, when valid, reads the full `ftyp` box (16–128 bytes) to detect Sony `heix` + `SHIF`. Ordinary phone HEIF/HEIC files (24/32-byte `ftyp`) remain within Android `BitmapFactory` `InputStream`'s rewind window and are handed back using the **original stock stream object** (`takeOriginalFromStart()`) to preserve CFI safety and native hardware decoding.
3. **Display P3 & Hue-Preserving BT.2100 Tone Mapping (`0.2.3`)**:
   - Uses Rust (`heic-rs`) to decode 60MP (`9504×6336`) Sony `.HIF` primaries into internal `RGB16` and inspects `colr/nclx` primaries and transfer characteristics.
   - Wide-gamut inputs (`HLG` or `BT.2020`/`Display P3` primaries) convert linear BT.2020→Display P3 and embed a standard 492-byte ICC v4.3 Display P3 profile into `HeifFrameInfo::mIccData`; standard sRGB `.HIF` files stay sRGB with empty `mIccData`.
   - For HLG (`transfer == 18`), applies a LUT-accelerated (`sqrt(Y)`-indexed) **ITU-R BT.2100 / BT.2408 hue-preserving transform** (`gamma = 1.15`, diffuse white `0.75 → 1.12` linear) with a C1-smooth exponential shoulder above `0.72` scaled uniformly by peak channel `M = max(R, G, B)`, eliminating per-channel warm-highlight hue shift and dark-toe crushing. Outputs `RGB565`, `RGBA8888`, `BGRA8888`, or `RGBA1010102` as requested.
4. **Dynamic Ultra HDR Gainmap & `BitmapRegionDecoder` Zoom Support (`0.2.0`–`0.2.3`)**:
   - Downsamples HLG primaries (~1024–1280 px long edge; `1188×792` for 60MP) into an uncompressed (zlib stored-block) **8-bit grayscale PNG** (`color_type = 0`, hitting Skia's `SkColorType::kGray_8` / `ALPHA_8` single-channel fast path, ~0.9 MB) where each pixel's gain equals the exact scalar highlight compression ratio `M / compressed`.
   - Dynamically computes per-image `maxRatio` at the 99.9th percentile (capped at `4.0`, normalized across full `[0..255]`, and omitted below `1.25` so flat HLG images stay Display P3 SDR without triggering HDR headroom dimming).
   - Validates the stable Android 14–16 `SkGainmapInfo` prefix (`0x00..0x5B`) default fingerprint before writing metadata, never touching trailing version-specific fields.
   - Uses a process-wide **8-entry Gainmap LRU cache** (including negative entries for omitted flat HLG photos) plus a lazy `DecodeQueue` fallback on cache miss, so `BitmapRegionDecoder::MakeFromStream` obtains the Gainmap immediately after `init()` and keeps zoomed tiles in HDR without re-decoding 60MP on warm hits.
5. **Concurrency & Memory Guardrails**:
   - Identical concurrent image requests share a single cached decode in memory (`~345 MiB` RGB16 per active primary; evicted as soon as the last reader releases it, while the ~0.9 MB Gainmap payload stays independent of the decode slot).
   - Distinct images are serialized via a bounded per-process FIFO queue (max 8 queued images, 64 active readers, 256 MiB queued compressed inputs; wait limits: 15s background / 250ms main thread).
   - Zygisk & `libhwui.so` symbol-call boundary (`native/module.cpp`) is compiled without LTO/CFI, while the HEIF adapter (`router.cpp`, `stream.cpp`, `decode_queue.cpp`, `gainmap.cpp`) enables cross-DSO CFI.

## Installation & Rollback

1. Flash `sony-heif-entry-0.2.3-arm64.zip` in Magisk or KernelSU (Zygisk enabled).
2. Reboot or restart target apps so new processes load the module.
3. Optional verification via ADB:
   ```sh
   adb logcat -s SonyHeif
   ```
   Look for `PLT hook commit=1`, `Optional Gainmap PLT hook commit=1`, `Sony primary 9504x6336 ... p3=1`, and `Injected Gainmap codec (... source=decode / cache-hit)` when opening and zooming an HLG `.HIF` photo.

**Rollback**: Disable or remove **Sony HEIF Entry** in your root manager and restart the framework/device (or create `/data/adb/modules/sony_heif_entry/disable` and reboot).

## Modifying & Building from Source

### Prerequisites

- **Android NDK**: `26.3.11579264` (Clang++ `aarch64-linux-android26` / `30`, `llvm-nm`, `llvm-readelf`, 16 KiB page alignment `-Wl,-z,max-page-size=16384`)
- **Rust**: Stable toolchain with target `aarch64-linux-android` (`rustup target add aarch64-linux-android`)
- **Host C++ Compiler (for host unit tests)**: MinGW-w64 `g++` (C++17)

### Build & Test Commands

1. Update linker path in [rust/.cargo/config.toml](rust/.cargo/config.toml) if your NDK path differs, or set `CARGO_TARGET_AARCH64_LINUX_ANDROID_LINKER`.
2. Build module ZIP + Android CLI probes:
   ```powershell
   .\build.ps1 -AndroidSdk "<path-to-android-sdk>" -RustToolchain "<path-to-rust-toolchain>"
   ```
   Outputs are written to `build/` and `dist/sony-heif-entry-0.2.3-arm64.zip`.
3. Run host Rust & C++ tests and verify ELF/ZIP integrity:
   ```powershell
   .\test.ps1 -RustToolchain "<path-to-rust-toolchain>"
   .\verify-package.ps1 -AndroidSdk "<path-to-android-sdk>"
   ```

### Key Files for Customization

- **Tone Mapping, Gamut & Gainmap Generation**: `rust/src/lib.rs` (BT.2020→Display P3 matrix, BT.2100 `gamma=1.15` shoulder curve, dynamic p99.9 `maxRatio`, uncompressed 8-bit grayscale PNG Gainmap)
- **Display P3 ICC, `SkGainmapInfo` ABI & Gainmap LRU Cache**: `native/gainmap.h` & `native/gainmap.cpp`
- **Target Apps**: `native/target_process.h` (main process names hooked on startup)
- **Memory & Queue Limits**: `native/decode_queue.cpp` / `rust/src/lib.rs`
- **Stream / `ftyp` Detection & RegionDecoder Wiring**: `native/stream.cpp`, `native/router.cpp`, & `native/module.cpp`

## License

MIT License — see [LICENSE](LICENSE), [LICENSE-ZYGISK.txt](LICENSE-ZYGISK.txt), and [THIRD_PARTY.md](THIRD_PARTY.md).
