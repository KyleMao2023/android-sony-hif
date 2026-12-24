# Android Sony HEIF Suite

[简体中文](README.zh-CN.md)

Enable **Sony Creators' App Wi-Fi HEIF transfer**, **system-level Sony `.HIF` viewing & sharing** (Gallery, WeChat, Creators' App), and **standalone 10-bit HIF / HLG mobile photo editing** on Android devices, without replacing stock apps or altering original camera files.

## Tested Environment

- **Device**: Xiaomi 14 Pro (`ARM64`)
- **OS**: Android 16 / HyperOS 3.0.308
- **Root / Hook** (for Zygisk & LSPosed modules): KernelSU + Zygisk Next + LSPosed
- **Target Apps**: Xiaomi Gallery, WeChat, Sony Creators' App `3.5.0` / `3.6.0` / `3.6.2`

## Components

| Component | Type | What It Does | Docs |
| --- | --- | --- | --- |
| **Sony HEIF Entry** (`0.3.2`) | Zygisk Module | Hooks `libhwui.so` `createHeifDecoder()` (plus optional Android 14+ `SkAndroidCodec::getGainmapAndroidCodec`) in Gallery, WeChat, and Creators' App; software-decodes Sony `heix + SHIF` `.HIF` (10-bit 4:2:0 / 4:2:2 / 4:2:2 HLG, both full `grid` primaries and CTB-padded single-item camera previews) with multi-core parallel decoding & AArch64 NEON packing, Display P3 ICC, luminance-driven halo-free BT.2100 tone mapping, and Ultra HDR Gainmap (including `BitmapRegionDecoder` zoom tiles), delegating standard phone HEIC back to the system decoder. | [English](sony-heif-module/README.md) · [中文](sony-heif-module/README.zh-CN.md) |
| **Creators HEIF Wi-Fi** (`0.2.0`) | LSPosed Module | Unlocks manual Wi-Fi HEIF selection and original-file transfer in Sony Creators' App `3.5.0` / `3.6.0+` (contract-validated) without altering global settings. | [English](creators-heif-lsposed/README.md) · [中文](creators-heif-lsposed/README.zh-CN.md) |
| **Sony HEIF Editor** (`0.1.0`) | Standalone Android App (API 34+, no root) | Pure-Rust 10-bit HEVC decoder + OpenGL ES 3.2 linear FP16 (`RGBA16F`) GPU darkroom for Sony `.HIF` (including 60MP grids & HLG) and JPEG, featuring two-tier proxy / 1:1 ROI zoom, live Android 14+ HDR preview, `BT.2100 C1`/`AgX`/`Filmic` tone curves, `.cube` 3D LUTs, non-destructive history, and tiled Ultra HDR JPEG export with preserved Sony EXIF. | [English](sony-heif-editor/README.md) · [中文](sony-heif-editor/README.zh-CN.md) |

## Quick Start (Prebuilt Releases)

1. *(Rooted viewing & transfer)* Flash `sony-heif-entry-0.3.2-arm64.zip` in Magisk or KernelSU (Zygisk enabled).
2. *(Rooted transfer)* Install `creators-heif-wifi-0.2.0.apk`, enable **Creators HEIF Wi-Fi** in LSPosed, and set its scope exclusively to **Creators' App (`jp.co.sony.ips.portalapp`)**.
3. Reboot or force-stop and relaunch Gallery, WeChat, and Creators' App so the new processes load the modules.
4. Connect your Sony camera via Creators' App Wi-Fi to preview thumbnails/screennails in full color & resolution and download original `.HIF` files. You can view and share them directly in Gallery and WeChat.
5. *(Optional, no root required)* Install `sony-heif-editor-0.1.0-arm64-*.apk` (Android 14+ / ARM64) to edit `.HIF` / HLG photos in 10-bit linear FP16 and export Ultra HDR / Display P3 / sRGB JPEGs.

## Building from Source

All three components include PowerShell build and verification scripts:

```powershell
# 1. Native Zygisk decoder module
cd sony-heif-module
.\build.ps1 -AndroidSdk "<path-to-android-sdk>" -RustToolchain "<path-to-rust-toolchain>"
.\test.ps1
.\verify-package.ps1 -AndroidSdk "<path-to-android-sdk>"

# 2. Creators' App LSPosed module
cd ..\creators-heif-lsposed
.\test.ps1 -AndroidSdk "<path-to-android-sdk>"
.\build.ps1 -AndroidSdk "<path-to-android-sdk>"
.\verify-package.ps1 -AndroidSdk "<path-to-android-sdk>"

# 3. Standalone 10-bit HIF/HLG Android editor
cd ..\sony-heif-editor
cargo test --offline --release --lib --manifest-path .\rust\Cargo.toml
.\build.ps1 -AndroidSdk "<path-to-android-sdk>" -RustToolchain "<path-to-rust-toolchain>"
```

See each component's README for toolchain details, architecture notes, and customization instructions.

## License

- [sony-heif-module/LICENSE](sony-heif-module/LICENSE) (MIT) · [Third-party notices](sony-heif-module/THIRD_PARTY.md)
- [creators-heif-lsposed/LICENSE](creators-heif-lsposed/LICENSE) (MIT) · [Third-party notices](creators-heif-lsposed/THIRD_PARTY.md)
- [sony-heif-editor/LICENSE](sony-heif-editor/LICENSE) (MIT) · Shares vendored `heic-rs` notices in [sony-heif-module/THIRD_PARTY.md](sony-heif-module/THIRD_PARTY.md)
