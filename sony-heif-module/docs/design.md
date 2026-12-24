# Sony HEIF system-entry module design

## Goal and authorization

Implement the system HEIF-entry adapter requested in this conversation as an uninstallable Magisk/KernelSU Zygisk module. Do not modify system files. Initial targets are the main processes of com.miui.gallery and com.tencent.mm. User supplied D:/Code/Android as the toolchain location.

The accepted in-chat approach is a Sony HEIF software backend behind the system HeifDecoder interface. Local source at D:/Code/Android-dev/heif-gallery/rust/heic-rs is available and contains the 4:2:2 mapping correction. Reuse a copy under this project, preserving upstream licenses; do not modify the source project.

## Architecture

- Zygisk module, ARM64, installs PLT interception for createHeifDecoder in already loaded libhwui.so inside the two target processes. No system overlay, property edits, service modifications, or APK patching.
- Returned router implements Android 16 HeifDecoder ABI. Sony files are selected by their ftyp compatible brand SHIF plus heix. Other streams retain the original decoder and original stream bytes.
- A bounded replay stream handles sniffing even when the input cannot rewind or report length. Sony input is read into a bounded buffer; Rust receives only the image bytes and does not need storage permissions or root.
- Pure Rust heic-rs software backend decodes the primary image, including the 3x3 Sony grid. A C ABI isolates its ownership from C++. Pixel conversion supports RGB565, RGBA8888, BGRA8888 and RGBA1010102.
- Since `0.2.0`–`0.3.2`, wide-gamut Sony `.HIF` images (`HLG` or `BT.2020`/`Display P3` primaries) convert to Display P3 and inject a standard 492-byte Display P3 ICC v4.3 profile into `HeifFrameInfo::mIccData` (sRGB sources stay untagged sRGB). HLG renders through a LUT-accelerated (`sqrt(Y)` OOTF) luminance-driven ITU-R BT.2100/BT.2408 curve (`gamma=1.15`, `white=1.12`, Display P3 linear luminance `Y`-driven C1 rational shoulder above `0.35`, plus constant-hue gamut projection toward neutral anchor `0.70 * y_out` to eliminate complementary-color `max(R,G,B)` border halos while preserving sky and sunset saturation), executed in parallel in-place during decode with dynamic chunk work-stealing, followed by AArch64 NEON scanline packing.
- Since `0.3.2`, non-`grid` single coded Sony HEIF items whose HEVC SPS omits a conformance cropping window (CTB-aligned padding `< 64` px on width/height, such as Creators' App `320×212` thumbnails coded at `320×256` and `1616×1080` 4:2:2 screennails coded at `1664×1088`) are admitted by preflight while keeping strict equality on `grid` tiles, and vendored `heic-rs` zero-copy crops `Decoded::Picture` frames to container `ispe` extents prior to color conversion and `irot` rotation. HLG Gainmap generation and LRU registration are skipped for small thumbnails (`max(width, height) <= 512`) so grid browsing remains fast Display P3 SDR without evicting full-resolution HDR cache entries.
- Since `0.3.0`, Rust release builds enable Thin LTO (`codegen-units = 1`, retaining `panic = "unwind"`), adaptive multi-core tile/color decoding (`available_parallelism().clamp(2, 6)`), zero-copy uncropped tile handoff and per-thread color scratch reuse in vendored `heic-rs`, single-buffer PNG Gainmap encoding with slice-by-4 CRC32, shared 4-lane 64-bit content hashing between `Router`/`Gainmap`/`DecodeQueue`, and stack-buffered `ReplayStream` with preallocated stream reads and lazy fallback decoder instantiation.
- On Android 14+ (API 34+), an optional PLT hook on `SkAndroidCodec::getGainmapAndroidCodec` injects a dynamically scaled uncompressed 8-bit grayscale PNG Gainmap (`color_type=0`, `SkColorType::kGray_8` / `ALPHA_8`, p99.9 `maxRatio` in `[1.25, 4.0]`, omitted below `1.25`) guarded by `SkGainmapInfo` prefix (`0x00..0x5B`) fingerprint verification. A process-wide 8-entry Gainmap LRU cache (with negative entries for omitted flat HLG images) plus a lazy `DecodeQueue` fallback bridges `BitmapRegionDecoder::MakeFromStream`'s `init()`-before-`decode()` Gainmap query so zoomed tiles retain HDR without re-decoding 60MP on warm hits.
- Failure returns false, never fabricates a preview as a full-resolution image. Encoded input <=128 MiB, output and total coded tile pixels <=80 megapixels, <=64 tiles, each <=16 MP and <=8192 per dimension. Every tile is preflighted against its actual slice-selected SPS. One process-wide Rust reservation covers decoding and the entire retained RGB16 lifetime.
- Since 0.1.3, a C++ queue shares immutable decoded pixels between independent decoders with byte-identical input. Identity uses length/hash plus full-byte equality. Each reader retains its own scanline cursor and output format. The last reader frees Rust pixels before advancing the FIFO for a different image. Ready results are not cached after all readers leave; a temporary bridge preserves a result for callers already waiting.
- Queue limits: 8 unique jobs including the active one, 64 acquire calls, and 256 MiB of admitted unique encoded inputs. These do not cap initialization buffers, codec scratch memory, or application Bitmaps. Background queue wait is 15 seconds; Android main-thread queue wait is 250 ms. Timeout affects only that waiter, not other readers or already-running backend work. Capacity/timeout failures remain possible. Each target process has an independent queue.
- Code and dependencies stay mapped after hooks are installed. Unrelated processes unload the Zygisk module. No hooks in system_server.

## Deliverables

Source, vendored decoder licenses, PowerShell build script using the existing NDK and Rust toolchain, installable module ZIP, command-line Android probe, README with installation/disable/uninstall instructions, and test evidence. Module archive contains no system/ directory.

## Verification

1. Host tests: file brand routing, replay/ownership, unsupported formats, truncated and oversized input, sample metadata, primary decode and output layout.
2. ARM64 probe: decode /sdcard/sony-hif/hif420.HIF, hif422.HIF and hif422hlg.HIF through the adapter and verify 9504x6336, row traversal and color packing; truncated input must fail cleanly.
3. Static module checks: Zygisk entry export, dependencies, architecture, archive contents, no scripts writing system paths.
4. End-to-end target application checks require module activation and fresh application processes. Report this separately from standalone probe success. Do not reboot the device automatically because root is temporary.

## Known coverage limits

The first version covers the loaded system libhwui factory. App-private decoders, late-loaded libraries, format filters, caches and separate region-decode paths may bypass it. Successful standalone primary decode does not prove WeChat/gallery zoom works; label any untested path explicitly.
