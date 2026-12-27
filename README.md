# Edit Sony HIF and HLG photos on Android without root

[简体中文](README.zh-CN.md) · [Android releases](https://github.com/KyleMao2023/android-sony-hif/releases) · [Windows viewer and Photoshop plug-in](https://github.com/KyleMao2023/windows-sony-hif)

**Already have a Sony `.HIF` file on your phone? All you need is Sony HEIF Editor.** Open the 10-bit original on an ARM64 phone running Android 14 or later. Adjust exposure and color, compare SDR and HDR previews, then export an HLG shot as an Ultra HDR JPEG or save an sRGB copy to share.

The editor works on its own. Two optional modules for rooted phones add viewing in selected apps and manual Wi-Fi imports through Sony Creators' App.

## Try your first HLG edit

1. Look for **Sony HEIF Editor** in [Releases](https://github.com/KyleMao2023/android-sony-hif/releases) and choose `sony-heif-editor-…-arm64-release.apk`. If the file is still on your camera, you can copy it to your phone with a card reader or computer.
2. Tap **打开 .HIF / 原图** (Open HIF / original) to choose a file. Try this route if your gallery doesn't list the photo. The editor UI is currently in Chinese.
3. Pick an HLG shot with bright clouds, a sunset or city lights. Lower the highlights and press and hold the image to compare it with the original. Tap **SDR / HDR** at the top right to compare previews. HDR display depends on your device and OS.
4. Tap **导出** (Export). The app saves a new copy in `Pictures/SonyHeifEditor` and leaves the original untouched. Keep full resolution or cap the long edge at 4096 or 2048 pixels.

| Where will you view it? | Export format |
| --- | --- |
| HDR-capable display and viewer | **Ultra HDR JPEG** for HDR sources. The editor uses a Display P3 base and generates a gain map when the image benefits from it. |
| Color-managed, wide-gamut SDR display | **Display P3 JPEG** |
| Messaging app, forum or website | **sRGB JPEG**. Choose 2048 pixels for a smaller file. |

> When the highlights need little extra brightness, the editor skips the gain map. Look for **含 Ultra HDR Gainmap** in the save confirmation to verify that one was written. Exports can retain shooting metadata, including GPS coordinates. Check the EXIF data before sharing publicly.

<table>
  <tr>
    <td width="50%" align="center">
      <img src="assets/images/editor-hlg-before.jpg" alt="Sony HEIF Editor opening a 60 MP HLG original at +0.00 EV with 17.9% HDR highlights" width="300" />
      <br /><sub><b>Initial view (+0.00 EV)</b>: 9504 × 6336 Sony HLG original with <code>17.9%</code> HDR highlight headroom above SDR white</sub>
    </td>
    <td width="50%" align="center">
      <img src="assets/images/editor-hlg-after.jpg" alt="Sony HEIF Editor pulling exposure to -2.38 EV in linear FP16 to recover blue sky and sunlit foliage" width="300" />
      <br /><sub><b>Exposure pulled (-2.38 EV)</b>: HDR highlight indicator drops to <code>0.0%</code>, recovering blue sky and sunlit foliage cleanly in linear FP16</sub>
    </td>
  </tr>
</table>

<p align="center">
  <img src="assets/images/editor-export-preview.jpg" alt="Final JPEG exported from Sony HEIF Editor" width="760" />
  <br /><sub>Exported result from the same 60 MP HLG original (compressed SDR preview for web; Ultra HDR export writes an accompanying gain map for HDR displays)</sub>
</p>

## Editing a set of photos

- **Check fine detail.** The editor decodes 10-bit Sony 4:2:0, 4:2:2 and 4:2:2 HLG files directly, including tested 9504 × 6336 photos. It processes color in linear FP16, uses a smaller preview for adjustments, loads source pixels as you zoom and renders exports in tiles.
- **Control the SDR version of an HDR photo.** In SDR preview, choose BT.2100, ACES Filmic, AgX, Filmic or a custom tone curve to shape the base image. Switch back to HDR to check bright areas.
- **Reuse a look across photos.** Adjust HSL or curves, or import a `.cube` 3D LUT. In History, tap **复制调色配方** (Copy adjustments), open the next photo and choose **粘贴配方** (Paste). Each shot keeps its own crop and rotation. Reopen the same original to resume its edit history.

[Editor guide and build instructions](sony-heif-editor/README.md)

## Optional modules for rooted phones

| Goal | Component | Scope |
| --- | --- | --- |
| View Sony HIF inside selected Android apps | [Sony HEIF Entry](sony-heif-module/README.md) (`0.3.3`) · ARM64 + Zygisk | Hooks `libhwui.so` in allowlisted processes configured via `/data/adb/sony_heif_entry/targets.txt` (no rebuild needed to add or remove apps). Standard phone HEIC stays on the stock decoder. Compatible Android 14+ setups also display HLG Ultra HDR highlights. |
| Select and import original HIF files manually over Wi-Fi in Creators' App | [Creators HEIF Wi-Fi](creators-heif-lsposed/README.md) (`0.2.0`) · LSPosed | Handles manual transfer. Pair with Entry (`0.3.2+`) for thumbnails and CTB-cropped previews. Keeps your global size preference and leaves auto import, USB transfer and camera push unchanged. |

Install the Entry ARM64 ZIP in your root manager and reboot (use a full reboot rather than repeated soft reboots). For Wi-Fi import, also install the Wi-Fi module APK, scope it to **Creators' App** (`jp.co.sony.ips.portalapp`) only in LSPosed, then force-stop and reopen the app. Both modules leave the stock APK and system partition intact. See each guide for configuration and removal instructions.

**Test coverage.** Tested on a Xiaomi 14 Pro running Android 16 / HyperOS 3.0.308 with KernelSU, Zygisk Next and LSPosed. Verified on Creators' App 3.5.0, 3.6.0 and 3.6.2. Real-device Entry `0.3.3` checks across the default allowlist:
- **Xiaomi Gallery, WeChat, Creators' App, Xiaomi File Manager (`com.android.fileexplorer`)**: browsing and normal viewing work (Gallery and WeChat verified with HLG Ultra HDR).
- **QQ (`com.tencent.mobileqq`)**: album preview and standard compressed sending work; sending as "Original" forwards the raw `.HIF` untouched, so recipients without Sony HIF support see thumbnails only and cannot open the original.
- **Xiaohongshu (`com.xingin.xhs`)**: album thumbnails load, but the publishing pipeline still blocks `.HIF` by its own format check—export a JPEG with Sony HEIF Editor instead.

Other operating systems, galleries and app versions may use different decoding or transfer paths.

<p align="center">
  <img src="assets/images/gallery-hif-preview.jpg" alt="Viewing a vertical night Sony HIF original directly inside Xiaomi Gallery with Sony HEIF Entry" width="280" />
  <br /><sub>With <b>Sony HEIF Entry</b> enabled, Xiaomi Gallery renders vertical night Sony <code>.HIF</code> originals directly (<code>HEIF</code> badge, double-tap zoom supported)</sub>
</p>

## Feedback and development

Please include your device, OS, camera model, shooting format, component and version. Indicate whether the problem occurs while opening a file, previewing, importing or exporting.

For PowerShell build instructions see [Editor](sony-heif-editor/README.md), [Entry](sony-heif-module/README.md) and [Wi-Fi](creators-heif-lsposed/README.md). The editor shares the vendored [heic-rs](sony-heif-module/rust/vendor/heic-rs) decoder. The full decoder tests require local sample files listed in the [test code](sony-heif-editor/rust/src/lib.rs).

MIT licenses for [Editor](sony-heif-editor/LICENSE), [Entry](sony-heif-module/LICENSE) and [Wi-Fi](creators-heif-lsposed/LICENSE). Third-party notices for [the shared decoder and Entry](sony-heif-module/THIRD_PARTY.md) and [Wi-Fi](creators-heif-lsposed/THIRD_PARTY.md).
