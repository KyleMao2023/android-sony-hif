# Sony HEIF Entry (`0.3.3`)

[简体中文](README.zh-CN.md)

A Zygisk module (API v4+, ARM64) that provides software decoding for Sony `.HIF` (`heix + SHIF`) photos—including **10-bit 4:2:0, 4:2:2, and 4:2:2 HLG** with **Display P3 wide gamut** and **optional Android 14+ Ultra HDR Gainmap injection**—by intercepting `libhwui.so` in allowlisted app processes configured via `/data/adb/sony_heif_entry/targets.txt`.

## Tested Environment

- **Device**: Xiaomi 14 Pro (`ARM64`)
- **OS**: Android 16 / HyperOS 3.0.308
- **Root Framework**: KernelSU + Zygisk Next
- **Verified Default Allowlist (`0.3.3`)**:
  - Xiaomi Gallery (`com.miui.gallery`), WeChat (`com.tencent.mm`), Sony Creators' App (`jp.co.sony.ips.portalapp`), Xiaomi File Manager (`com.android.fileexplorer`) — browsing and normal viewing verified (Gallery & WeChat verified with HLG Ultra HDR).
  - QQ (`com.tencent.mobileqq`) — album preview and standard compressed sending work; sending as "Original" forwards raw `.HIF` bytes untouched, so recipients without Sony HIF support see thumbnails only.
  - Xiaohongshu (`com.xingin.xhs`) — album browsing works via `libhwui` fallback, but its publishing pipeline rejects `.HIF` with its own format check.

## How It Works

1. **External Allowlist + Zygisk Companion (`0.3.3`) & PLT Hooks**:
   - On first install, `customize.sh` seeds `/data/adb/sony_heif_entry/targets.txt` (preserved across upgrades; deleting the file falls back to the built-in 6-app list). A lightweight `REGISTER_ZYGISK_COMPANION` handler caches the file by `stat()` (`dev/ino/size/mtime`) with 200 ms socket timeouts and evaluates exact names (`com.tencent.mobileqq`), main + subprocess prefixes (`com.tencent.mobileqq*`), or subprocess-only patterns (`com.tencent.mobileqq:*`), while rejecting bare `*` wildcards for safety. Editing `targets.txt` takes effect as soon as the target app is force-stopped and reopened—no module rebuild or reboot required.
   - In matched processes, installs a mandatory PLT hook on `libhwui.so`'s `createHeifDecoder()`, plus an **optional** Android 14+ (API 34+) PLT hook on `SkAndroidCodec::getGainmapAndroidCodec` when all required `libhwui.so` Skia symbols resolve via `dlsym` (silently degrading to Display P3 SDR otherwise). No `/system` files, properties, SELinux rules, or target APKs are modified.
2. **Staged `ftyp` Probing**: Reads the 8-byte ISO BMFF box header first and, when valid, reads the full `ftyp` box (16–128 bytes) to detect Sony `heix` + `SHIF`. Ordinary phone HEIF/HEIC files (24/32-byte `ftyp`) remain within Android `BitmapFactory` `InputStream`'s rewind window and are handed back using the **original stock stream object** (`takeOriginalFromStart()`) to preserve CFI safety and native hardware decoding.
3. **Display P3 & Luminance-Driven BT.2100 Tone Mapping (`0.2.3`–`0.3.2`)**:
   - Uses Rust (`heic-rs`) compiled with Thin LTO (`codegen-units = 1`) and adaptive multi-core threading (up to 6 worker threads on 8-core ARM64 devices) to decode both 60MP (`9504×6336`) Sony `.HIF` `grid` primaries and non-`grid` single-item previews (such as camera-served `320×212` / `1616×1080` Creators' App thumbnails & screennails whose HEVC SPS omits a conformance cropping window, zero-copy cropped to container `ispe` before `irot` rotation) into internal `RGB16` with zero-copy tile handoff and per-thread color scratch reuse.
   - Wide-gamut inputs (`HLG` or `BT.2020`/`Display P3` primaries) convert linear BT.2020→Display P3 and embed a standard 492-byte ICC v4.3 Display P3 profile into `HeifFrameInfo::mIccData`; standard sRGB `.HIF` files stay sRGB with empty `mIccData`.
   - For HLG (`transfer == 18`), runs a dynamic-chunk parallel **luminance-driven ITU-R BT.2100 / BT.2408 transform** (`gamma = 1.15`, diffuse white `0.75 → 1.12` linear, Display P3 linear luminance `Y`-driven C1 rational shoulder above `0.35`, plus constant-hue gamut projection toward neutral anchor `0.70 * y_out`) in-place during decode, avoiding both per-channel ACES hue shifts and `max(R,G,B)` complementary-color cutout halos (e.g., bright blue sky against orange foliage) while eliminating per-pixel `expf()` and big.LITTLE stragglers. Scanline output uses bit-exact multiply/divide-free quantization with AArch64 NEON (`vld3q_u16`/`vst4_u8`) packing for `RGBA8888`/`BGRA8888` (~100 ms per 60MP image), alongside `RGB565` and `RGBA1010102`.
4. **Dynamic Ultra HDR Gainmap & `BitmapRegionDecoder` Zoom Support (`0.2.0`–`0.3.2`)**:
   - Parallel-downsamples HLG primaries and detail previews (long edge `> 512 px`; small grid thumbnails like `320×212` stay fast Display P3 SDR without churning the Gainmap LRU cache) into a single-buffer uncompressed (zlib stored-block, slice-by-4 CRC32) **8-bit grayscale PNG** (`color_type = 0`, hitting Skia's `SkColorType::kGray_8` / `ALPHA_8` single-channel fast path, ~0.9 MB for 60MP `1188×792`) where each pixel's gain equals the exact post-gamut-map luminance ratio `Y_hdr / Y_sdr`.
   - Dynamically computes per-image `maxRatio` at the 99.9th percentile (capped at `4.0`, LUT-normalized across full `[0..255]`, and omitted below `1.25` so flat HLG images stay Display P3 SDR without triggering HDR headroom dimming).
   - Validates the stable Android 14–16 `SkGainmapInfo` prefix (`0x00..0x5B`) default fingerprint before writing metadata, never touching trailing version-specific fields.
   - Uses a process-wide **8-entry Gainmap LRU cache** (keyed by a single 4-lane 64-bit hash shared with `DecodeQueue`, including negative entries for omitted flat HLG photos) plus a lazy `DecodeQueue` fallback on cache miss, so `BitmapRegionDecoder::MakeFromStream` obtains the Gainmap immediately after `init()` and keeps zoomed tiles in HDR without re-decoding 60MP on warm hits.
5. **Concurrency & Memory Guardrails**:
   - Identical concurrent image requests share a single cached decode in memory (`~345 MiB` RGB16 per active primary; evicted as soon as the last reader releases it, while the ~0.9 MB Gainmap payload stays independent of the decode slot).
   - Distinct images are serialized via a bounded per-process FIFO queue (max 8 queued images, 64 active readers, 256 MiB queued compressed inputs; wait limits: 15s background / 250ms main thread).
   - Zygisk & `libhwui.so` symbol-call boundary (`native/module.cpp`) is compiled without LTO/CFI, while the HEIF adapter (`router.cpp`, `stream.cpp`, `decode_queue.cpp`, `gainmap.cpp`) enables cross-DSO CFI.

## Installation, Target Configuration & Rollback

1. Flash `sony-heif-entry-0.3.3-arm64.zip` in Magisk or KernelSU (Zygisk enabled).
2. Perform a full reboot so Zygisk Next loads the updated module and companion cleanly.
3. *(Optional)* Edit `/data/adb/sony_heif_entry/targets.txt` (root) to add or comment out target process names, then force-stop and reopen the target app:
   ```text
   # Exact process name, pkg* (main + :subprocesses), or pkg:* (:subprocesses only)
   com.miui.gallery
   com.tencent.mm
   jp.co.sony.ips.portalapp
   com.tencent.mobileqq
   com.xingin.xhs
   com.android.fileexplorer
   ```
4. Optional verification via ADB:
   ```sh
   adb logcat -s SonyHeif
   ```
   Look for `PLT hook commit=1 process=<name> source=config`, `Optional Gainmap PLT hook commit=1`, `Sony primary 9504x6336 ... p3=1`, and `Injected Gainmap codec (... source=decode / cache-hit)` when opening and zooming an HLG `.HIF` photo.

**Rollback**: Disable or remove **Sony HEIF Entry** in your root manager and restart the framework/device (or create `/data/adb/modules/sony_heif_entry/disable` and reboot). To disable only a single app, comment out its line in `/data/adb/sony_heif_entry/targets.txt` and restart that app.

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
   Outputs are written to `build/` and `dist/sony-heif-entry-0.3.3-arm64.zip`.
3. Run host Rust & C++ tests and verify ELF/ZIP integrity:
   ```powershell
   .\test.ps1 -RustToolchain "<path-to-rust-toolchain>"
   .\verify-package.ps1 -AndroidSdk "<path-to-android-sdk>"
   ```

### Key Files for Customization

- **Tone Mapping, Gamut & Gainmap Generation**: `rust/src/lib.rs` (BT.2020→Display P3 matrix, luminance-driven BT.2100 `gamma=1.15` C1 rational shoulder + constant-hue gamut anchor `0.70`, dynamic p99.9 `maxRatio`, uncompressed 8-bit grayscale PNG Gainmap)
- **Display P3 ICC, `SkGainmapInfo` ABI & Gainmap LRU Cache**: `native/gainmap.h` & `native/gainmap.cpp`
- **Target Allowlist & Config Parser**: `native/target_process.h` & `native/module.cpp` (built-in default allowlist + `/data/adb/sony_heif_entry/targets.txt` parser and Zygisk Companion cache)
- **Memory & Queue Limits**: `native/decode_queue.cpp` / `rust/src/lib.rs`
- **Stream / `ftyp` Detection & RegionDecoder Wiring**: `native/stream.cpp`, `native/router.cpp`, & `native/module.cpp`

## License

MIT License — see [LICENSE](LICENSE), [LICENSE-ZYGISK.txt](LICENSE-ZYGISK.txt), and [THIRD_PARTY.md](THIRD_PARTY.md).
