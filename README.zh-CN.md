# 在 Android 直接修索尼 HIF / HLG，无需 Root

[English](README.md) · [下载 Android 版](https://github.com/KyleMao2023/android-sony-hif/releases) · [Windows 看图与 Photoshop 插件](https://github.com/KyleMao2023/windows-sony-hif/blob/main/README.zh-CN.md)

**手机里已经有索尼 `.HIF` 原片？只需安装 Sony HEIF Editor。** 在 Android 14 及以上的 ARM64 手机上，直接打开 10-bit 照片，调整曝光和色彩，切换 SDR / HDR 预览，再把 HLG 照片导出为 Ultra HDR JPEG，或另存一份普通 JPG 发给朋友。

编辑器可独立使用。只有在其他应用里直接看 HIF，或通过 Creators' App 手动无线导入原片，才需要下方的 Root 模块。

## 第一次修一张 HLG 照片

1. 从 [Releases](https://github.com/KyleMao2023/android-sony-hif/releases) 选择 **Sony HEIF Editor** 的 `sony-heif-editor-…-arm64-release.apk`。如果原片还在相机里，可先用读卡器或电脑把 `.HIF` 复制到手机。
2. 点 **「打开 .HIF / 原图」**，从文件选择器选片。即使系统相册里看不到这张照片，也可以试这个入口。
3. 找一张带亮云、夕阳或灯光的 HLG 照片。调低高光，长按画面对比原图，再轻点右上角 **SDR / HDR** 比较两种预览。HDR 显示效果取决于设备和系统支持。
4. 点 **「导出」**。新副本保存在 `Pictures/SonyHeifEditor`，原片保持不变。可以选原尺寸，或限制长边为 4096 / 2048 像素。

| 用途 | 选哪种格式 |
| --- | --- |
| 在兼容的 HDR 屏幕和应用上看高光 | **Ultra HDR JPEG**，仅 HDR 源图可选。使用 Display P3 底图，按内容生成增益图（Gainmap）。 |
| 在支持色彩管理的设备上看广色域 SDR | **Display P3 JPEG** |
| 发到聊天软件、论坛或网页 | **sRGB JPEG**，想减小文件可选长边 2048 像素。 |

> 画面高光增益很小时，编辑器会省略增益图。保存后出现「含 Ultra HDR Gainmap」才表示已写入。导出的 JPG 会尽量保留拍摄信息，公开分享前请检查 EXIF 中的位置数据。

<table>
  <tr>
    <td width="50%" align="center">
      <img src="assets/images/editor-hlg-before.jpg" alt="Sony HEIF Editor 打开 60MP HLG 原片（曝光 +0.00 EV，HDR 高光 17.9%）" width="300" />
      <br /><sub><b>初始状态（+0.00 EV）</b>：直读 9504 × 6336 索尼 HLG 原片，直方图显示 <code>HDR 高光 17.9%</code></sub>
    </td>
    <td width="50%" align="center">
      <img src="assets/images/editor-hlg-after.jpg" alt="Sony HEIF Editor 线性 FP16 拉低曝光 -2.38 EV 找回蓝天与高光树叶细节" width="300" />
      <br /><sub><b>线性 FP16 压曝光（-2.38 EV）</b>：<code>HDR 高光</code> 降至 <code>0.0%</code>，蓝天与高光树叶层次完整找回</sub>
    </td>
  </tr>
</table>

<p align="center">
  <img src="assets/images/editor-export-preview.jpg" alt="Sony HEIF Editor 调色导出成品预览" width="760" />
  <br /><sub>同一张 60MP HLG 原片经编辑器调整后的导出成品（网页内为压缩 SDR 预览；开启 Ultra HDR 导出时可自动写入 Gainmap，在兼容 HDR 屏幕上还原高光亮度）</sub>
</p>

## 修一组照片时可以这样用

- **放大看细节**　支持索尼 10-bit 4:2:0、4:2:2 和 4:2:2 HLG。编辑器直接解码原片，用线性 FP16 处理颜色。已测试 9504 × 6336 的照片。全图调整用较小的预览图，放大后按视野读取原始像素，导出时分块渲染。
- **同时照顾 HDR 和 SDR**　在 SDR 预览里选 BT.2100、ACES Filmic、AgX、Filmic 或自定义映射曲线，调整普通屏幕上看到的底图。换回 HDR 预览检查高光。
- **把第一张的颜色用到下一张**　调好 HSL、曲线或 `.cube` 3D LUT 后，在历史记录中点「复制调色配方」。打开另一张，点「粘贴配方」，保留这张的裁剪和旋转。重新打开同一原片还可以继续之前的编辑。

[编辑器使用与构建说明](sony-heif-editor/README.zh-CN.md)

## 可选的 Root 模块

| 我还想做什么 | 需要什么 | 作用范围 |
| --- | --- | --- |
| 在指定应用里直接看索尼 HIF | [Sony HEIF Entry](sony-heif-module/README.zh-CN.md)（`0.3.3`）· ARM64 + Zygisk | 在白名单进程中接管 `libhwui.so` 解码索尼 HIF，支持通过 `/data/adb/sony_heif_entry/targets.txt` 免重编增删应用；普通手机 HEIC 仍交给系统。兼容的 Android 14+ 环境还可显示 HLG 高光。 |
| 在 Creators' App 里通过 Wi-Fi 手动选片并导入 HIF 原图 | [Creators HEIF Wi-Fi](creators-heif-lsposed/README.zh-CN.md)（`0.2.0`）· LSPosed | 负责手动传输，建议搭配 Entry（`0.3.2+`）看缩略图和裁切后的预览大图。保留全局传输尺寸偏好，自动导入、USB 传输与相机推送沿用原行为。 |

安装时在 Root 管理器中刷入 Entry 的 ARM64 ZIP 并执行完整重启。还要无线导入时，再安装 Wi-Fi 模块 APK，在 LSPosed 中仅勾选 **Creators' App**（`jp.co.sony.ips.portalapp`），强行停止并重新打开该应用。两项功能都不需要修改原厂 APK 或系统分区。白名单编辑与卸载步骤见各模块说明。

**实测范围**　模块主要在 Xiaomi 14 Pro、Android 16 / HyperOS 3.0.308、KernelSU + Zygisk Next + LSPosed 上测试，Creators' App 测试记录覆盖 `3.5.0`、`3.6.0` 和 `3.6.2`。Entry `0.3.3` 默认白名单在实机上的表现如下：
- **小米相册、微信、Creators' App、小米文件管理（`com.android.fileexplorer`）**：正常预览与查看（小米相册与微信已测 HLG Ultra HDR 显示）。
- **QQ（`com.tencent.mobileqq`）**：支持选图预览与常规压缩发送；勾选「原图」时 QQ 直接透传原始 `.HIF` 不做二次转码，未安装解码模块的接收方只能看到缩略图、无法打开原图。
- **小红书（`com.xingin.xhs`）**：选图列表可正常浏览，但发布流程自身格式校验会拦截 `.HIF`，发小红书建议直接用免 Root 编辑器导出 JPEG。

其他系统、相册或应用版本可能使用不同的解码和传输方式。

<p align="center">
  <img src="assets/images/gallery-hif-preview.jpg" alt="启用 Sony HEIF Entry 后在小米相册中直接浏览竖拍夜景索尼 HIF 原图" width="280" />
  <br /><sub>启用 <b>Sony HEIF Entry</b> 后，小米相册直接浏览竖拍夜景索尼 <code>.HIF</code> 原图（左上角 <code>HEIF</code> 标识，支持双击超清放大）</sub>
</p>

## 反馈与开发

遇到问题时请附设备和系统版本、相机型号、拍摄格式、使用的组件及版本，并说明是打不开原片、预览异常、无法导入还是导出异常。

从源码构建请分别查看 [Editor](sony-heif-editor/README.zh-CN.md)、[Entry](sony-heif-module/README.zh-CN.md) 和 [Wi-Fi](creators-heif-lsposed/README.zh-CN.md) 的 PowerShell 脚本说明。编辑器复用仓库中的 [heic-rs](sony-heif-module/rust/vendor/heic-rs)。运行完整解码测试需自行准备 [测试代码](sony-heif-editor/rust/src/lib.rs) 指定的样片。

三个组件均采用 MIT 许可，详见 [Editor](sony-heif-editor/LICENSE)、[Entry](sony-heif-module/LICENSE)、[Wi-Fi](creators-heif-lsposed/LICENSE)。第三方来源见 [解码库与 Entry](sony-heif-module/THIRD_PARTY.md) 和 [Wi-Fi](creators-heif-lsposed/THIRD_PARTY.md)。
