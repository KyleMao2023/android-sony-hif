# Android Sony HEIF Suite（安卓索尼 HEIF 套件）

[English](README.md)

在 Android 设备上打通 **Sony Creators' App Wi-Fi 预览/导入 `.HIF` 原图**、**系统级索尼 `.HIF` 看图/微信发送** 与 **独立 10-bit HIF / HLG 移动端暗房修图** 全链路，不修改系统分区或官方应用安装包，也不改动相机原始文件。

## 测试环境

- **设备**：Xiaomi 14 Pro（`ARM64`）
- **系统**：Android 16 / HyperOS 3.0.308
- **Root / 框架**（仅 Zygisk 与 LSPosed 模块需要）：KernelSU + Zygisk Next + LSPosed
- **实测应用**：小米相册、微信、Sony Creators' App `3.5.0` / `3.6.0` / `3.6.2`

## 包含组件

| 组件 | 类型 | 功能说明 | 说明文档 |
| --- | --- | --- | --- |
| **Sony HEIF Entry**（`0.3.2`） | Zygisk 模块 | 在相册、微信、Creators' App 主进程中接管 `libhwui.so` 的 `createHeifDecoder()`（并在 Android 14+ 可选接管 `SkAndroidCodec::getGainmapAndroidCodec`）；对 Sony `heix + SHIF` `.HIF`（10-bit 4:2:0 / 4:2:2 / 4:2:2 HLG，含全尺寸 `grid` 原图与相机下发的 CTB 填充单图预览）进行多核并行软件解码与 AArch64 NEON 打包，输出 Display P3 广色域与无白边亮度驱动 BT.2100 色调映射，并为 HLG 动态生成 Ultra HDR Gainmap（支持放大分块），普通手机 HEIF/HEIC 交回原系统解码。 | [English](sony-heif-module/README.md) · [中文](sony-heif-module/README.zh-CN.md) |
| **Creators HEIF Wi-Fi**（`0.2.0`） | LSPosed 模块 | 解除 Sony Creators' App `3.5.0` / `3.6.0+`（反射契约校验）通过 Wi-Fi 手动浏览/导入相机 `.HIF` 原图的格式限制，不影响全局传输设置与其他格式。 | [English](creators-heif-lsposed/README.md) · [中文](creators-heif-lsposed/README.zh-CN.md) |
| **Sony HEIF Editor**（`0.1.0`） | 独立 Android 应用（API 34+，免 Root） | 复用仓库内纯 Rust 10-bit HEVC 解码核与 OpenGL ES 3.2 线性 FP16（`RGBA16F`）GPU 管线，直接高精度编辑索尼 `.HIF`（含 60MP 网格与 HLG）及 JPEG，支持双层代理 + 1:1 ROI 放大、Android 14+ 实时 HDR 预览、`BT.2100 C1`/`AgX`/`Filmic` 色调映射、`.cube` 3D LUT、无损操作历史与分块导出 Ultra HDR JPEG（保留索尼 EXIF）。 | [English](sony-heif-editor/README.md) · [中文](sony-heif-editor/README.zh-CN.md) |

## 快速安装（使用 Release 预编译包）

1. *（需 Root：系统看图与预览）* 在 Magisk 或 KernelSU（需开启 Zygisk）中刷入 `sony-heif-entry-0.3.2-arm64.zip`。
2. *（需 Root：Wi-Fi 导入）* 安装 `creators-heif-wifi-0.2.0.apk`，在 LSPosed 中启用 **Creators HEIF Wi-Fi**，并将作用域仅勾选 **Creators' App (`jp.co.sony.ips.portalapp`)**。
3. 重启或强行停止并重新打开相册、微信及 Creators' App。
4. 在 Creators' App 中通过 Wi-Fi 手动浏览相机照片（正常分辨率、方向与色彩预览）并导入 `.HIF` 原图，随后即可在系统相册、微信等应用中直接预览与发送。
5. *（可选，免 Root）* 在 Android 14+ ARM64 设备安装 `sony-heif-editor-0.1.0-arm64-*.apk`，直接对 `.HIF` / HLG 照片进行 10-bit 线性 FP16 调色并导出 Ultra HDR / Display P3 / sRGB JPEG。

## 从源码编译与修改

三个子项目均附带 PowerShell 构建与测试脚本：

```powershell
# 1. 编译 Zygisk 原生解码模块
cd sony-heif-module
.\build.ps1 -AndroidSdk "<Android SDK 路径>" -RustToolchain "<Rust 工具链路径>"
.\test.ps1
.\verify-package.ps1 -AndroidSdk "<Android SDK 路径>"

# 2. 编译 Creators' App LSPosed 模块
cd ..\creators-heif-lsposed
.\test.ps1 -AndroidSdk "<Android SDK 路径>"
.\build.ps1 -AndroidSdk "<Android SDK 路径>"
.\verify-package.ps1 -AndroidSdk "<Android SDK 路径>"

# 3. 编译独立 10-bit HIF / HLG Android 编辑器
cd ..\sony-heif-editor
cargo test --offline --release --lib --manifest-path .\rust\Cargo.toml
.\build.ps1 -AndroidSdk "<Android SDK 路径>" -RustToolchain "<Rust 工具链路径>"
```

各组件的源码结构、限制说明及自定义参数调整请分别查看子目录 README。

## 开源许可

- [sony-heif-module/LICENSE](sony-heif-module/LICENSE)（MIT） · [第三方来源与声明](sony-heif-module/THIRD_PARTY.md)
- [creators-heif-lsposed/LICENSE](creators-heif-lsposed/LICENSE)（MIT） · [第三方来源与声明](creators-heif-lsposed/THIRD_PARTY.md)
- [sony-heif-editor/LICENSE](sony-heif-editor/LICENSE)（MIT） · 共享 `heic-rs` 第三方声明见 [sony-heif-module/THIRD_PARTY.md](sony-heif-module/THIRD_PARTY.md)
