# Sony HEIF Editor（`0.1.0`，索尼 10-bit HIF / HLG 轻量暗房编辑器）

[English](README.md)

基于仓库内自研纯 Rust 10-bit HEVC 软件解码核（`heic-rs`）与 **OpenGL ES 3.2 线性 FP16（`RGBA16F`）GPU 管线** 打造的独立 Android（API 34+ / ARM64）单图编辑器，无需 Root 或 Zygisk 模块即可直接打开并高精度编辑索尼相机 `.HIF`（含 60MP 3×3 网格、HLG 与单图 CTB 填充预览图）及 8-bit / Ultra HDR JPEG。

## 核心特性

1. **真 10-bit 与线性 HDR 浮点管线**
   - 直接解码 Sony `10-bit 4:2:0 / 4:2:2 / 4:2:2 HLG` `.HIF` 至 `RGB16`，不经过系统 8-bit 截断；对缺少 HEVC conformance window 的单图与内嵌 `thmb` 缩略图按容器 `ispe` 零拷贝裁切，避免边缘灰条。
   - 所有调色（曝光、高光/阴影、色温、HSL、曲线）均在 **线性 Display P3 `RGBA16F`** 中运行，完整保留 HLG 2–4 档高光余量。
2. **60MP 流畅交互 + 分块无损导出**
   - **双层代理渲染**：打开后生成 `2560px` 线性 `RGBA16F` 纹理用于 60–120fps 实时交互；双指放大超过 `1.55x` 时按视口自动加载 `1:1` 源像素区域（ROI）。
   - **分块离屏导出**：点击导出时按 `1024×1024` 分块调用 GPU 渲染，避免 OOM，支持导出 **Ultra HDR JPEG（Display P3 底图 + Gainmap + 保留索尼 EXIF）**、Display P3 SDR JPEG 与 sRGB JPEG。
3. **实时 HDR 预览与可拓展渲染架构**
   - Android 14+ `RGBA16F` + `DATASPACE_SCRGB_LINEAR` 实时 HDR 预览，支持一键切换 HDR/SDR 预览与长按原图对比。
   - 内置可切换色调映射曲线（`BT.2100 C1` / `AgX` / `Filmic`）与 `.cube` 3D LUT（`GL_TEXTURE_3D`）导入支持。
4. **轻量级操作过程记录（零原图拷贝）**
   - 仅在应用私有目录保存每张照片的 JSON 操作历史时间轴与 `240px` 缩略图，可随时撤销/重做、回跳任意历史步骤，并支持通过系统文件选择器 / 相册再次打开时自动恢复历史记录。

## 编译与安装

```powershell
# 1. 运行 Rust 编解码单元测试（包含 60MP 真机样本测试）
cargo test --offline --release --lib --manifest-path .\sony-heif-editor\rust\Cargo.toml

# 2. 编译 ARM64 APK（自动编译 Rust 静态库 + NDK C++ + Gradle 打包与 JVM 单测）
.\sony-heif-editor\build.ps1 -AndroidSdk "<Android SDK 路径>" -RustToolchain "<Rust 工具链路径>"
# 或构建启用 R8 压缩的 Release APK：
.\sony-heif-editor\build.ps1 -Release -AndroidSdk "<Android SDK 路径>" -RustToolchain "<Rust 工具链路径>"

# 3. 安装到手机（Android 14+ / ARM64）
adb install -r .\sony-heif-editor\dist\sony-heif-editor-0.1.0-arm64-debug.apk
```

## 开源许可

MIT License —— 详见 [LICENSE](LICENSE)，共享底层解码核第三方声明见 [sony-heif-module/THIRD_PARTY.md](../sony-heif-module/THIRD_PARTY.md)。
