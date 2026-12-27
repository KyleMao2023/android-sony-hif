# Sony HEIF Entry（`0.3.3`）

[English](README.md)

基于 Zygisk API v4+（ARM64）的系统级索尼 `.HIF`（`heix + SHIF`）软解模块：按 `/data/adb/sony_heif_entry/targets.txt` 外置白名单在目标应用进程中接管 `libhwui.so`，补齐 Android 端对 **10-bit 4:2:0、4:2:2、4:2:2 HLG** 索尼原图的解码、**Display P3 广色域显色**与 **Android 14+ Ultra HDR Gainmap**（含放大分块）支持。

## 测试环境

- **设备**：Xiaomi 14 Pro（`ARM64`）
- **系统**：Android 16 / HyperOS 3.0.308
- **Root 框架**：KernelSU + Zygisk Next
- **实测默认白名单（`0.3.3`）**：
  - 小米相册（`com.miui.gallery`）、微信（`com.tencent.mm`）、Sony Creators' App（`jp.co.sony.ips.portalapp`）、小米文件管理（`com.android.fileexplorer`）：正常预览与查看（小米相册与微信已测 HLG Ultra HDR 显示）。
  - QQ（`com.tencent.mobileqq`）：支持选图预览与常规压缩发送；勾选「原图」时 QQ 直接透传 `.HIF` 原文件不做二次转码，未装解码模块的接收方仅能看到缩略图。
  - 小红书（`com.xingin.xhs`）：选图列表经回退路径可正常浏览，但发布流程自身格式校验仍会拦截 `.HIF`。

## 工作原理

1. **外置白名单 + Zygisk Companion（`0.3.3`）与进程内 PLT Hook**：
   - 首次安装由 `customize.sh` 生成 `/data/adb/sony_heif_entry/targets.txt`（升级模块保留用户配置，删除该文件则自动回退内置 6 应用默认列表）。通过轻量级 `REGISTER_ZYGISK_COMPANION` 伴生服务按 `stat()`（`dev/ino/size/mtime`）缓存配置（200 ms 超时保护），支持精确进程名（`com.tencent.mobileqq`）、主进程及子进程前缀（`com.tencent.mobileqq*`）和仅子进程（`com.tencent.mobileqq:*`），出于安全拒绝全局 `*` 通配符。修改 `targets.txt` 后只需强行停止并重开目标应用即可生效，无需重新编译或重启手机。
   - 在命中的进程中强制接管 `libhwui.so` 的 `createHeifDecoder()`；在 Android 14+（API 34+）且所需 Skia 符号全部解析成功时，额外安装可选的 `SkAndroidCodec::getGainmapAndroidCodec` PLT Hook（低版本或符号缺失时静默降级为 Display P3 SDR）。不改动 `/system` 分区、系统属性、SELinux 规则或应用 APK。
2. **分级 `ftyp` 探测**：先读取 8 字节 ISO BMFF 盒头，仅在有效 `ftyp`（16–128 字节）范围继续读取至盒尾，判断是否为 Sony `heix + SHIF`。普通手机拍摄的 HEIF/HEIC（24/32 字节头）保留在 `BitmapFactory` `InputStream` 的可回退窗口内，通过 `takeOriginalFromStart()` 将**未经包装的原系统流对象**交回系统解码器。
3. **Display P3 广色域、亮度驱动无白边 BT.2100 色调映射与多核/NEON 加速（`0.2.3`–`0.3.2`）**：
   - 通过开启 Thin LTO（`codegen-units = 1`）与自适应多核并发（8 核 ARM64 设备上使用 6 线程）的 Rust（`heic-rs`）解码最高 60MP（`9504×6336`）的索尼 `grid` 主图以及相机下发的非 `grid` 单图预览（如 Creators' App 的 `320×212` 缩略图与 `1616×1080` 详情预览图；对缺少 HEVC conformance window 的 CTB 填充单图在色彩转换和 `irot` 旋转前按容器 `ispe` 零拷贝裁切）至 `RGB16`，包含无裁剪图块零拷贝交接与色彩转换按线程复用临时缓冲，并根据 `colr/nclx` 区分源色域与传递曲线。
   - 仅当源图为 HLG 或广色域（BT.2020 / Display P3）时，执行 BT.2020→Display P3 线性矩阵转换，并向 `HeifFrameInfo::mIccData` 写入标准 492 字节 ICC v4.3 Display P3 Profile；普通 sRGB `.HIF` 保持 sRGB 原样输出。
   - 遇到 HLG（`transfer == 18`）时，在解码阶段通过动态小块抢占多线程原地完成**亮度驱动 ITU-R BT.2100 / BT.2408 曲线**（`gamma = 1.15`，漫反射白 `0.75 → 1.12` 线性白，高于 `0.35` 采用 Display P3 线性亮度 `Y` 驱动的 C1 平滑有理肩部，并对超色域高光沿恒色相线向 `0.70 * y_out` 中性锚点投影），既消除逐通道 ACES 导致的夕阳暖色偏黄与暗部死黑，也彻底根除 `max(R,G,B)` 肩部在蓝天与橙黄树梢等互补色边界产生的白色“抠图边”，且无需逐像素 `expf()` 或额外肩部查找表；扫描行输出采用逐比特精确的无乘除量化与 AArch64 NEON（`vld3q_u16`/`vst4_u8`）打包（60MP 扫描行约 `100 ms`），按上层需求输出 `RGB565`、`RGBA8888`、`BGRA8888` 或 `RGBA1010102`。
4. **动态 Ultra HDR Gainmap 与 `BitmapRegionDecoder` 放大支持（`0.2.0`–`0.3.2`）**：
   - 解码长边 `> 512 px` 的 HLG 主图与详情预览图时并行下采样并以单缓冲直写（zlib stored-block + slice-by-4 CRC32）生成长边约 1024–1280 px（60MP 对应 `1188×792`）的无压缩 **8-bit 灰度 PNG**（`color_type = 0`，走 Skia `SkColorType::kGray_8` / `ALPHA_8` 单通道路径，约 0.9 MB），逐像素增益等于色域映射后的真实 HDR/SDR 亮度比 `Y_hdr / Y_sdr`，在 HDR 屏幕上准确还原高光动态范围与天空层次；`320×212` 等小缩略图仅走快速 Display P3 SDR，避免冲刷 Gainmap LRU 缓存。
   - 按整图 99.9% 分位数动态计算 `maxRatio`（上限 `4.0`，查表归一化吃满 `[0..255]` 精度；低于 `1.25` 的平光图自动省略 Gainmap，避免无意义切入 HDR 模式引发全局闪暗）。
   - 写入前校验 Android 14–16 稳定的 `SkGainmapInfo` 前缀（`0x00..0x5B`）默认值指纹，不触碰尾部版本差异字段，防止跨版本 ABI 越界。
   - 维护进程级 **8 项 Gainmap LRU 缓存**（与 `DecodeQueue` 共享单次 4 路 64-bit 快速哈希，含平光图负缓存）与冷启动惰性解码兜底，使 `BitmapRegionDecoder::MakeFromStream` 在 `init()` 之后即可零重解拿到 Gainmap，放大切块同样保持 HDR。
5. **并发与内存保护**：
   - 并发打开同一张图片时共享内存中的只读解码结果（单张 60MP RGB16 约 `345 MiB`，最后一个读取者释放后立即回收；约 0.9 MB 的 Gainmap 独立于解码槽存活）。
   - 不同图片通过进程内有界 FIFO 队列排队（最多 8 张排队任务、64 个等待读取者、256 MiB 已准入压缩输入；等待上限为后台 15 秒 / 主线程 250 毫秒）。
   - Zygisk 与 `libhwui.so` 符号调用边界（`native/module.cpp`）单独编译为非 LTO / 非 CFI 对象；HEIF 适配器与缓存（`router.cpp`、`stream.cpp`、`decode_queue.cpp`、`gainmap.cpp`）保留跨 DSO CFI 保护。

## 安装、白名单配置与回退

1. 在 Magisk 或 KernelSU（需已开启 Zygisk）中刷入 `sony-heif-entry-0.3.3-arm64.zip`。
2. 建议执行一次完整重启，使 Zygisk Next 干净加载新版本与 Companion。
3. *（可选）* 用 Root 编辑 `/data/adb/sony_heif_entry/targets.txt` 增删或注释目标进程名，保存后强行停止并重新打开对应应用即生效：
   ```text
   # 支持精确进程名、pkg*（主进程 + :子进程）、pkg:*（仅 :子进程）
   com.miui.gallery
   com.tencent.mm
   jp.co.sony.ips.portalapp
   com.tencent.mobileqq
   com.xingin.xhs
   com.android.fileexplorer
   ```
4. 可选通过 ADB 查看运行日志：
   ```sh
   adb logcat -s SonyHeif
   ```
   正常接管后会输出 `PLT hook commit=1 process=<进程名> source=config` 与 `Optional Gainmap PLT hook commit=1`，打开并放大 HLG 原图时会出现 `Sony primary 9504x6336 ... p3=1` 及 `Injected Gainmap codec (... source=decode / cache-hit)`。

**回退方式**：在 Root 管理器中停用或卸载 **Sony HEIF Entry** 并重启框架/手机（紧急情况下可用 root 创建 `/data/adb/modules/sony_heif_entry/disable` 后重启）。若只需关闭单个应用，直接在 `/data/adb/sony_heif_entry/targets.txt` 中注释对应行并重启该应用即可。

## 修改与从源码编译

### 环境准备

- **Android NDK**：`26.3.11579264`（需启用 16 KiB 页对齐 `-Wl,-z,max-page-size=16384`）
- **Rust**：Stable 工具链 + `aarch64-linux-android` 目标（`rustup target add aarch64-linux-android`）
- **主机 C++ 编译器（用于跑单元测试）**：MinGW-w64 `g++`（C++17）

### 编译与验证命令

1. 按需调整 [rust/.cargo/config.toml](rust/.cargo/config.toml) 中的 NDK `linker` 路径（或设置 `CARGO_TARGET_AARCH64_LINUX_ANDROID_LINKER`）。
2. 编译模块压缩包与设备探针工具：
   ```powershell
   .\build.ps1 -AndroidSdk "<Android SDK 路径>" -RustToolchain "<Rust 工具链路径>"
   ```
   构建产物输出在 `build/` 与 `dist/sony-heif-entry-0.3.3-arm64.zip`。
3. 运行主机单元测试与包结构/ELF 校验：
   ```powershell
   .\test.ps1 -RustToolchain "<Rust 工具链路径>"
   .\verify-package.ps1 -AndroidSdk "<Android SDK 路径>"
   ```

### 常见二次开发入口

- **Tone Mapping、色域与 Gainmap 生成**：`rust/src/lib.rs`（BT.2020→Display P3 矩阵、亮度驱动 BT.2100 `gamma=1.15` C1 有理肩部与恒色相锚点 `0.70`、动态 p99.9 `maxRatio` 与 8-bit 灰度 PNG Gainmap）
- **Display P3 ICC、`SkGainmapInfo` ABI 校验与 Gainmap LRU 缓存**：`native/gainmap.h`、`native/gainmap.cpp`
- **目标应用外置白名单与 Companion 缓存**：`native/target_process.h`、`native/module.cpp`（默认白名单、`/data/adb/sony_heif_entry/targets.txt` 解析与伴生进程缓存）
- **内存与排队阈值**：`native/decode_queue.cpp` / `rust/src/lib.rs`
- **流探测、回退边界与分块解码串联**：`native/stream.cpp`、`native/router.cpp`、`native/module.cpp`

## 开源许可

MIT License —— 详见 [LICENSE](LICENSE)、[LICENSE-ZYGISK.txt](LICENSE-ZYGISK.txt) 与 [THIRD_PARTY.md](THIRD_PARTY.md)。
