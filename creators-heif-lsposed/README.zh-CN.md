# Creators HEIF Wi-Fi（`0.2.0`）

[English](README.md)

独立 LSPosed 模块：在保留 Sony 官方 APK、签名、账号数据与相机固件的前提下，为 **Sony Creators' App `3.5.0` / `3.6.0+`**（`jp.co.sony.ips.portalapp`，已在 `3.5.0` / `350607302` 与 `3.6.0` / `360610200` 验证）主进程解锁**通过 Wi-Fi 手动浏览并导入 `.HIF` 原图**。

建议搭配 [Sony HEIF Entry](../sony-heif-module/README.zh-CN.md) 在 Creators' App、小米相册和微信中看图。Entry `0.3.2` 增加了对相机预览图填充边缘的裁切处理，`0.3.3` 进一步支持外置目标白名单。

## 测试环境

- **设备**：Xiaomi 14 Pro（`ARM64`）
- **系统**：Android 16 / HyperOS 3.0.308
- **框架**：KernelSU + Zygisk Next + LSPosed
- **目标应用**：Sony Creators' App `3.5.0`（`350607302`）/ `3.6.0`（`360610200`）

## 运行时改动范围

- 允许手动浏览界面的 `PtpPullItem` 在格式为 HEIF 时被勾选；并通过弱引用校验 `PtpPullFileToTransfer` 来源是否确实由手动条目 `getFilesToTransfer()` 生成。
- 自动导入、差异导入、USB 传输与相机端推送保持原行为不变。
- 让手动 Wi-Fi HEIF 复用官方缩略图回调与后续下载逻辑，跳过提前返回的 `UNSUPPORTED_CONTENT` 分支，并通过一次性回调守卫（`OnceImageCallback`）防止重复触发。
- 仅在该次手动 HEIF 下载 `Runnable` 的线程作用域内将尺寸临时指定为 **Original**，不修改应用全局 `2M / 原图` 偏好设置，不影响 JPEG/RAW/MP4。
- 无需额外权限、不做任何机型或 iOS 伪装；安装钩子前通过反射完整校验目标类、方法、字段与下载器构造函数契约（同时兼容 `3.5.0` 的 `Copy$MtpObjectDownloaderCallback` 与 `3.6.0+` 的 `MtpObjectDownloader$IDownloadObjectCallback`），若后续版本破坏契约则自动关闭并回滚。

## 安装与回退

1. 如需预览，请先安装并启用 **Sony HEIF Entry**（Zygisk 模块）。相机下发的预览图带有填充边缘时，建议使用 `0.3.2` 或更高版本。
2. 安装 `creators-heif-wifi-0.2.0.apk`。
3. 打开 **LSPosed 管理器**，启用 **Creators HEIF Wi-Fi**，并在作用域中**仅勾选 Creators' App（`jp.co.sony.ips.portalapp`）**。
4. 强行停止并重新启动 Creators' App，通过 Wi-Fi 连接相机后手动挑图，即可选择 `.HIF` 原图导入手机。
5. 可在 LSPosed 日志中看到 `CreatorsHeif: installed 7 hooks for <版本号> manual Wi-Fi HEIF`（如 `3.6.0`）。

**回退方式**：在 LSPosed 中停用本模块（或直接卸载 APK），随后重启 Creators' App 即可恢复默认行为。

## 修改与从源码编译

### 环境准备

- **JDK 17**（`javac`、`java`、`jar`、`keytool`）
- **Android SDK Platform 34**（`platforms/android-34/android.jar`）
- **Android SDK Build-Tools 34.0.0**（`aapt2`、`zipalign`、`apksigner`）及 `cmdline-tools/lib/r8.jar`（D8）
- 纯原生脚本编译，无需 Gradle 或联网拉取 Maven 依赖。

### 编译与验证命令

```powershell
.\test.ps1 -AndroidSdk "<Android SDK 路径>"
.\build.ps1 -AndroidSdk "<Android SDK 路径>"
.\verify-package.ps1 -AndroidSdk "<Android SDK 路径>"
```

编译产物位于 `dist/creators-heif-wifi-0.2.0.apk` 与 `dist/creators-contract-probe.jar`。  
提示：本地编译会在 `build/local-signing.jks` 生成自签名密钥（已加入 `.gitignore`），后续若需覆盖升级自己编译的 APK，保留该密钥即可。

## 开源许可

MIT License —— 详见 [LICENSE](LICENSE) 与 [THIRD_PARTY.md](THIRD_PARTY.md)。
