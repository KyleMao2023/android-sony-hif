# Sony HEIF Editor（`0.1.0`，索尼 10-bit HIF / HLG 轻量暗房编辑器）

[English](README.md)

在 Android 14 及以上的 ARM64 手机上直接打开索尼 `.HIF` 原片，也可以编辑普通 JPEG 和 Ultra HDR JPEG。应用可独立运行，无需 Root 或 Zygisk。它基于仓库中适配的 [heic-rs](../sony-heif-module/THIRD_PARTY.md) 解码 10-bit HEVC，通过 OpenGL ES 进行线性 FP16 处理。

## 核心特性

1. **真 10-bit 与线性 HDR 浮点管线**
   - 直接解码 Sony `10-bit 4:2:0 / 4:2:2 / 4:2:2 HLG` `.HIF` 至 `RGB16`，不经过系统 8-bit 截断；对缺少 HEVC conformance window 的单图与内嵌 `thmb` 缩略图按容器 `ispe` 零拷贝裁切，避免边缘灰条。
   - 在线性 Display P3 `RGBA16F` 工作缓冲区中处理图像，可调曝光、高光、阴影、白平衡、HSL 和曲线。
2. **6000 万像素照片编辑与分块 JPEG 导出**
   - 调整时使用长边不超过 `2560px` 的预览代理；大图双指放大超过 `1.55x` 时按视口自动加载 `1:1` 源像素区域（ROI）。
   - GPU 按 `1024×1024` 分块离屏渲染并另存 JPEG 副本（尽量保留索尼 EXIF），可选 sRGB 或 Display P3，HDR 源图还可选 Ultra HDR。估算 99.9 分位峰值增益低于 `1.25x` 时会省略增益图，保存后可查看提示中是否出现 **「含 Ultra HDR Gainmap」**。
3. **实时 HDR 预览与可拓展渲染架构**
   - 打开 HDR 照片后轻点 **SDR / HDR** 切换预览，长按画面对比原图。设备与系统支持时优先尝试 10-bit HLG，其次为 FP16 scRGB，均不可用时回退到 SDR。
   - 用 BT.2100、ACES Filmic、AgX、Filmic 或自定义映射曲线调整 SDR 底图；支持导入 `.cube` 3D LUT（`GL_TEXTURE_3D`），可在历史记录中跨照片复制/粘贴调色配方，保留每张照片各自的裁剪和旋转。
4. **轻量级操作过程记录（零原图拷贝）**
   - 仅在应用私有目录保存每张照片的 JSON 操作历史时间轴与 `240px` 缩略图，可随时撤销/重做、回跳任意历史步骤，并支持通过系统文件选择器 / 相册再次打开时自动恢复历史记录。

## 编译与安装

请在仓库根目录运行。先核对 [build.ps1](build.ps1) 中的 Android SDK、JDK、Rust 路径和 [config.toml](rust/.cargo/config.toml) 中的 NDK 链接器路径。Rust 离线构建需要预先缓存依赖；完整测试还需要在 `heic-android-audit/samples/` 中准备仓库未附带的本地样片（文件名与预期尺寸见 [测试代码](rust/src/lib.rs)）。

```powershell
# 1. 可选：备好本地样片后运行完整 Rust 解码测试
cargo test --offline --release --lib --manifest-path .\sony-heif-editor\rust\Cargo.toml

# 2. 编译 ARM64 调试版 APK（自动编译 Rust 静态库 + NDK C++ + Gradle 打包与 JVM 单测）
.\sony-heif-editor\build.ps1 -AndroidSdk "<Android SDK 路径>" -RustToolchain "<Rust 工具链路径>"

# 或构建启用 R8 压缩的 Release APK（配置 signing.properties 或环境变量时自动签名，否则输出未签名包）：
.\sony-heif-editor\build.ps1 -Release -AndroidSdk "<Android SDK 路径>" -RustToolchain "<Rust 工具链路径>"

# 3. 在本机连接的设备上安装调试版
adb install -r .\sony-heif-editor\dist\sony-heif-editor-0.1.0-arm64-debug.apk
```

### Release 签名配置

若需使用自己的持久化发布证书签名 Release APK，请在 `sony-heif-editor/signing.properties`（已被 `.gitignore` 忽略）中填写：

```properties
storeFile=release-keystore.jks
storePassword=<keystore 密码>
keyAlias=<密钥别名>
keyPassword=<密钥密码>
```

也可通过环境变量 `SONY_EDITOR_KEYSTORE_FILE`、`SONY_EDITOR_KEYSTORE_PASSWORD`、`SONY_EDITOR_KEY_ALIAS`、`SONY_EDITOR_KEY_PASSWORD` 传入。请妥善备份密钥文件，切勿将 `*.jks` 或 `signing.properties` 提交至 Git。

## 开源许可

MIT License —— 详见 [LICENSE](LICENSE)，共享底层解码核第三方声明见 [sony-heif-module/THIRD_PARTY.md](../sony-heif-module/THIRD_PARTY.md)。
