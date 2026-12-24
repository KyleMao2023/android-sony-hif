pub mod color;
pub mod ffi;

use crate::color::{
    F16_ONE, TRANSFER_BT709, TRANSFER_HLG,
    TRANSFER_SRGB, TRANSFER_UNSPECIFIED, color_tables, f32_to_f16, p3_hdr_to_sdr_luma_gamut,
    rgb16_pixel_to_linear_p3, srgb_oetf_u8,
};
use heic_rs::{
    ChromaFormat, context::Context, meta::iref::RefKind, props::colr::Nclx,
};

pub const MAX_INPUT: usize = 128 * 1024 * 1024;
pub const MAX_PIXELS: u64 = 80_000_000;
const MAX_TILE_PIXELS: u64 = 16_000_000;
const MAX_TILE_COUNT: usize = 64;
const MAX_THUMB_PIXELS: u64 = 4_000_000;
const MAX_SINGLE_ITEM_CTB_PADDING: u32 = 64;

#[derive(Debug, Default, Clone, Copy, PartialEq, Eq)]
#[repr(C)]
pub struct EditorHifInfo {
    pub width: u32,
    pub height: u32,
    pub bit_depth: u32,
    pub chroma: u32,
    pub primaries: u32,
    pub transfer: u32,
    pub is_hlg: u32,
    pub has_exif: u32,
    pub has_thumbnail: u32,
    pub grid_rows: u32,
    pub grid_columns: u32,
    pub tile_width: u32,
    pub tile_height: u32,
}

/// Fast check on file header bytes to distinguish HEIF/HIF from JPEG/PNG/WebP.
pub fn is_heif_container(bytes: &[u8]) -> bool {
    if bytes.len() < 16 {
        return false;
    }
    if &bytes[4..8] != b"ftyp" {
        return false;
    }
    matches!(heic_rs::ftyp::parse(bytes), Ok(ft) if ft.effective.is_decodable())
}

fn check_coded_size(width: u32, height: u32, total: &mut u64) -> Result<(), String> {
    let pixels = u64::from(width) * u64::from(height);
    if width == 0 || height == 0 || width > 8192 || height > 8192 || pixels > MAX_TILE_PIXELS {
        return Err("coded tile size limit".into());
    }
    *total = total.checked_add(pixels).ok_or("tile pixel overflow")?;
    if *total > MAX_PIXELS {
        return Err("total coded tile pixel limit".into());
    }
    Ok(())
}

fn validate_declared_vs_sps(
    declared: (u32, u32),
    actual: (u32, u32),
    is_grid: bool,
) -> Result<(), String> {
    if is_grid {
        if declared != actual {
            return Err("SPS and tile size differ".into());
        }
        return Ok(());
    }
    if declared.0 == 0 || declared.1 == 0 || declared.0 > actual.0 || declared.1 > actual.1 {
        return Err("SPS and primary size differ".into());
    }
    if (actual.0 - declared.0) >= MAX_SINGLE_ITEM_CTB_PADDING
        || (actual.1 - declared.1) >= MAX_SINGLE_ITEM_CTB_PADDING
    {
        return Err("SPS padding exceeds CTB bound".into());
    }
    Ok(())
}

fn preflight_tiles(ctx: &Context<'_>, p: &heic_rs::ImageInfo) -> Result<(), String> {
    if u64::from(p.coded_width) * u64::from(p.coded_height) > MAX_PIXELS {
        return Err("coded output pixel limit".into());
    }
    let derivation = ctx.grid(ctx.meta.primary).map_err(|e| e.to_string())?;
    let tiles = if let Some((g, ids)) = &derivation {
        if (g.output_width, g.output_height) != (p.coded_width, p.coded_height) {
            return Err("grid and primary size differ".into());
        }
        ids.clone()
    } else {
        vec![ctx.meta.primary]
    };
    if tiles.is_empty() || tiles.len() > MAX_TILE_COUNT {
        return Err("tile count limit".into());
    }
    let mut total = 0;
    let mut first = None;
    for id in tiles {
        let props = ctx.props(id).map_err(|e| e.to_string())?;
        let hvcc = props.hvcc.as_ref().ok_or("tile hvcC missing")?;
        let data = ctx.item_data(id).map_err(|e| e.to_string())?;
        let slices = hvcc.split_nals(&data).map_err(|e| e.to_string())?;
        let (cw, ch, actual) =
            heic_rs::hevc::preflight_still(&hvcc.parameter_sets(), &slices)
                .map_err(|e| e.to_string())?;
        check_coded_size(cw, ch, &mut total)?;
        if !matches!(actual.bit_depth, 8 | 10)
            || !matches!(actual.chroma, ChromaFormat::Yuv420 | ChromaFormat::Yuv422)
        {
            return Err("unsupported coded pixel format".into());
        }
        let declared = ctx.coded_size(id, &props).map_err(|e| e.to_string())?;
        validate_declared_vs_sps(declared, (actual.width, actual.height), derivation.is_some())?;
        if (p.bit_depth, p.chroma) != (actual.bit_depth, actual.chroma) {
            return Err("SPS and primary pixel format differ".into());
        }
        let key = (actual.width, actual.height, actual.bit_depth, actual.chroma);
        if first.is_some_and(|v| v != key) {
            return Err("inconsistent tile geometry or format".into());
        }
        first = Some(key);
    }
    if let Some((g, _)) = derivation {
        let (tw, th, _, _) = first.ok_or("no tiles")?;
        let (w, h) = (u64::from(g.output_width), u64::from(g.output_height));
        let (cols, rows) = (u64::from(g.columns), u64::from(g.rows));
        if w <= u64::from(tw) * (cols - 1)
            || w > u64::from(tw) * cols
            || h <= u64::from(th) * (rows - 1)
            || h > u64::from(th) * rows
        {
            return Err("grid footprint is inconsistent".into());
        }
    }
    Ok(())
}

fn encoded_color(ctx: &Context<'_>) -> Result<Nclx, String> {
    let primary = ctx.props(ctx.meta.primary).map_err(|e| e.to_string())?;
    if let Some(nclx) = primary.nclx {
        return Ok(nclx);
    }
    if let Some((_, tiles)) = ctx.grid(ctx.meta.primary).map_err(|e| e.to_string())? {
        if let Some(&first) = tiles.first() {
            if let Some(nclx) = ctx.props(first).map_err(|e| e.to_string())?.nclx {
                return Ok(nclx);
            }
        }
    }
    Ok(Nclx::default())
}

fn find_thumbnail_item(ctx: &Context<'_>) -> Option<u32> {
    ctx.meta
        .refs
        .iter()
        .find(|r| r.kind == RefKind::Thmb && r.to.contains(&ctx.meta.primary))
        .map(|r| r.from)
}

pub fn extract_exif_bytes(ctx: &Context<'_>) -> Option<Vec<u8>> {
    let id = ctx.exif_item(ctx.meta.primary)?;
    let data = ctx.item_data(id).ok()?;
    let tiff = heic_rs::metadata::exif_tiff(&data).ok()?;
    Some(tiff.to_vec())
}

fn probe_with_context(bytes: &[u8], ctx: &Context<'_>) -> Result<EditorHifInfo, String> {
    let p = heic_rs::probe(bytes).map_err(|e| e.to_string())?;
    if p.width == 0 || p.height == 0 || u64::from(p.width) * u64::from(p.height) > MAX_PIXELS {
        return Err("pixel limit".into());
    }
    preflight_tiles(ctx, &p)?;
    let color = encoded_color(ctx)?;
    if !matches!(
        u32::from(color.transfer),
        TRANSFER_BT709 | TRANSFER_UNSPECIFIED | TRANSFER_SRGB | TRANSFER_HLG
    ) {
        return Err("unsupported transfer curve".into());
    }
    let chroma = match p.chroma {
        ChromaFormat::Monochrome => 0,
        ChromaFormat::Yuv420 => 1,
        ChromaFormat::Yuv422 => 2,
        ChromaFormat::Yuv444 => 3,
    };
    let g = p.grid;
    Ok(EditorHifInfo {
        width: p.width,
        height: p.height,
        bit_depth: p.bit_depth.into(),
        chroma,
        primaries: u32::from(color.primaries),
        transfer: u32::from(color.transfer),
        is_hlg: u32::from(u32::from(color.transfer) == TRANSFER_HLG),
        has_exif: u32::from(ctx.exif_item(ctx.meta.primary).is_some()),
        has_thumbnail: u32::from(find_thumbnail_item(ctx).is_some()),
        grid_rows: g.map_or(1, |g| g.rows),
        grid_columns: g.map_or(1, |g| g.columns),
        tile_width: g.map_or(p.width, |g| g.tile_width),
        tile_height: g.map_or(p.height, |g| g.tile_height),
    })
}

pub fn probe_bytes(bytes: &[u8]) -> Result<EditorHifInfo, String> {
    if bytes.is_empty() || bytes.len() > MAX_INPUT {
        return Err("input size limit".into());
    }
    let ctx = Context::open(bytes).map_err(|e| e.to_string())?;
    probe_with_context(bytes, &ctx)
}

/// Decodes the embedded HEIF `thmb` item (when present as a single coded HEVC item)
/// into display-ready `RGBA8` (Display P3 / SDR tone-mapped if HLG) for instant preview
/// while the 60MP primary image finishes decoding.
pub fn decode_thumbnail_rgba8(bytes: &[u8]) -> Result<Option<(u32, u32, Vec<u8>)>, String> {
    if bytes.is_empty() || bytes.len() > MAX_INPUT {
        return Err("input size limit".into());
    }
    let ctx = Context::open(bytes).map_err(|e| e.to_string())?;
    let Some(thmb_id) = find_thumbnail_item(&ctx) else {
        return Ok(None);
    };
    if ctx.grid(thmb_id).map_err(|e| e.to_string())?.is_some() {
        return Ok(None);
    }
    let props = ctx.props(thmb_id).map_err(|e| e.to_string())?;
    let Some(hvcc) = props.hvcc.as_ref() else {
        return Ok(None);
    };
    let (cw, ch) = ctx.coded_size(thmb_id, &props).map_err(|e| e.to_string())?;
    if cw == 0 || ch == 0 || u64::from(cw) * u64::from(ch) > MAX_THUMB_PIXELS {
        return Ok(None);
    }
    let data = ctx.item_data(thmb_id).map_err(|e| e.to_string())?;
    let nals = hvcc.split_nals(&data).map_err(|e| e.to_string())?;
    let params = hvcc.parameter_sets();
    if params.is_empty() {
        return Ok(None);
    }
    let (sps_w, sps_h, actual) =
        heic_rs::hevc::preflight_still(&params, &nals).map_err(|e| e.to_string())?;
    if u64::from(sps_w) * u64::from(sps_h) > MAX_THUMB_PIXELS {
        return Ok(None);
    }
    validate_declared_vs_sps((cw, ch), (actual.width, actual.height), false)?;
    let mut frame = heic_rs::hevc::decode_still(&params, &nals).map_err(|e| e.to_string())?;
    frame.validate().map_err(|e| e.to_string())?;
    if cw > frame.width || ch > frame.height {
        return Err("thumbnail ispe dimensions exceed decoded picture".into());
    }
    if (frame.width, frame.height) != (cw, ch) {
        frame.width = cw;
        frame.height = ch;
        frame.validate().map_err(|e| e.to_string())?;
    }
    let primary_nclx = encoded_color(&ctx).unwrap_or_default();
    let nclx = props.nclx.unwrap_or(primary_nclx);
    let mut img = heic_rs::color::convert(
        &frame,
        None,
        nclx,
        heic_rs::PixelLayout::Rgb16,
        MAX_THUMB_PIXELS,
        None,
    )
    .map_err(|e| e.to_string())?;
    if !props.transforms.is_empty() {
        img = heic_rs::transform::apply_all(img, &props.transforms).map_err(|e| e.to_string())?;
    }
    let t = color_tables();
    let primaries = u32::from(nclx.primaries);
    let transfer = u32::from(nclx.transfer);
    let pixel_count = (img.width as usize) * (img.height as usize);
    let mut rgba = Vec::with_capacity(pixel_count * 4);
    for px in img.data.chunks_exact(6) {
        let rgb = [
            u16::from_ne_bytes([px[0], px[1]]),
            u16::from_ne_bytes([px[2], px[3]]),
            u16::from_ne_bytes([px[4], px[5]]),
        ];
        let lin_p3 = rgb16_pixel_to_linear_p3(t, rgb, primaries, transfer);
        let sdr = if transfer == TRANSFER_HLG {
            p3_hdr_to_sdr_luma_gamut(lin_p3)
        } else {
            [
                lin_p3[0].clamp(0.0, 1.0),
                lin_p3[1].clamp(0.0, 1.0),
                lin_p3[2].clamp(0.0, 1.0),
            ]
        };
        rgba.push(srgb_oetf_u8(t, sdr[0]));
        rgba.push(srgb_oetf_u8(t, sdr[1]));
        rgba.push(srgb_oetf_u8(t, sdr[2]));
        rgba.push(255);
    }
    Ok(Some((img.width, img.height, rgba)))
}

pub struct EditorDecodedImage {
    pub info: EditorHifInfo,
    /// Native-endian RGB16 primary image pixels, preserving raw 10-bit/16-bit precision
    /// and source transfer/gamut (NO baked SDR tone-mapping).
    pub rgb16: Vec<u8>,
    pub exif_tiff: Vec<u8>,
}

fn default_threads() -> usize {
    std::thread::available_parallelism()
        .map(|n| n.get().clamp(2, 6))
        .unwrap_or(4)
}

/// Decodes the primary image into raw `RGB16` without destructive tone-mapping,
/// preserving full 10-bit precision and HLG dynamic range for the linear FP16 GPU pipeline.
pub fn decode_raw(bytes: &[u8]) -> Result<EditorDecodedImage, String> {
    if bytes.is_empty() || bytes.len() > MAX_INPUT {
        return Err("input size limit".into());
    }
    let ctx = Context::open(bytes).map_err(|e| e.to_string())?;
    let info = probe_with_context(bytes, &ctx)?;
    let exif_tiff = extract_exif_bytes(&ctx).unwrap_or_default();

    let threads = default_threads();
    let mut options = heic_rs::DecodeOptions::default()
        .with_layout(heic_rs::PixelLayout::Rgb16)
        .with_max_pixels(Some(MAX_PIXELS))
        .with_alpha(false);
    options.threads = Some(threads);

    let image = heic_rs::decode(bytes, &options).map_err(|e| e.to_string())?;
    if (image.width, image.height) != (info.width, info.height) {
        return Err("decoded dimensions differ from metadata".into());
    }
    let expected_bytes = (info.width as usize) * (info.height as usize) * 6;
    if image.data.len() != expected_bytes {
        return Err("decoded buffer size mismatch".into());
    }

    Ok(EditorDecodedImage {
        info,
        rgb16: image.data,
        exif_tiff,
    })
}

impl EditorDecodedImage {
    #[inline(always)]
    fn read_rgb16(&self, idx: usize) -> [u16; 3] {
        let base = idx * 6;
        [
            u16::from_ne_bytes([self.rgb16[base], self.rgb16[base + 1]]),
            u16::from_ne_bytes([self.rgb16[base + 2], self.rgb16[base + 3]]),
            u16::from_ne_bytes([self.rgb16[base + 4], self.rgb16[base + 5]]),
        ]
    }

    /// Parallel linear-light box/area downsample into packed `RGBA16F` (`4 * u16` per pixel)
    /// in **Linear Display P3** space (`alpha = 1.0`).
    pub fn build_linear_p3_proxy_f16(&self, max_long_edge: u32) -> (u32, u32, Vec<u16>) {
        let sw = self.info.width;
        let sh = self.info.height;
        let max_edge = max_long_edge.max(64);
        let (dw, dh) = if sw.max(sh) <= max_edge {
            (sw, sh)
        } else if sw >= sh {
            let dh = ((u64::from(sh) * u64::from(max_edge) + u64::from(sw) / 2) / u64::from(sw))
                .max(1) as u32;
            (max_edge, dh)
        } else {
            let dw = ((u64::from(sw) * u64::from(max_edge) + u64::from(sh) / 2) / u64::from(sh))
                .max(1) as u32;
            (dw, max_edge)
        };

        let mut out = vec![0u16; (dw as usize) * (dh as usize) * 4];
        let t = color_tables();
        let primaries = self.info.primaries;
        let transfer = self.info.transfer;
        let sw_u = sw as usize;
        let sh_u = sh as usize;
        let dw_u = dw as usize;
        let dh_u = dh as usize;

        let x_bounds: Vec<(usize, usize)> = (0..dw_u)
            .map(|dx| {
                let x0 = (dx * sw_u) / dw_u;
                let mut x1 = ((dx + 1) * sw_u) / dw_u;
                if x1 <= x0 {
                    x1 = (x0 + 1).min(sw_u);
                }
                (x0, x1)
            })
            .collect();

        let render_rows = |y_start: usize, dst_slice: &mut [u16]| {
            let row_count = dst_slice.len() / (dw_u * 4);
            for local_y in 0..row_count {
                let dy = y_start + local_y;
                let y0 = (dy * sh_u) / dh_u;
                let mut y1 = ((dy + 1) * sh_u) / dh_u;
                if y1 <= y0 {
                    y1 = (y0 + 1).min(sh_u);
                }
                let dst_row = &mut dst_slice[local_y * dw_u * 4..(local_y + 1) * dw_u * 4];
                for (dx, &(x0, x1)) in x_bounds.iter().enumerate() {
                    let mut acc = [0.0f32; 3];
                    let count = ((y1 - y0) * (x1 - x0)) as f32;
                    for sy in y0..y1 {
                        let row_off = sy * sw_u;
                        for sx in x0..x1 {
                            let rgb = self.read_rgb16(row_off + sx);
                            let p3 = rgb16_pixel_to_linear_p3(t, rgb, primaries, transfer);
                            acc[0] += p3[0];
                            acc[1] += p3[1];
                            acc[2] += p3[2];
                        }
                    }
                    let inv = 1.0 / count;
                    let off = dx * 4;
                    dst_row[off] = f32_to_f16(acc[0] * inv);
                    dst_row[off + 1] = f32_to_f16(acc[1] * inv);
                    dst_row[off + 2] = f32_to_f16(acc[2] * inv);
                    dst_row[off + 3] = F16_ONE;
                }
            }
        };

        let threads = default_threads();
        if threads <= 1 || dh_u < 64 {
            render_rows(0, &mut out);
        } else {
            let rows_per_chunk = (dh_u / (threads * 4)).max(8);
            let chunk_u16 = rows_per_chunk * dw_u * 4;
            let next_y = std::sync::atomic::AtomicUsize::new(0);
            let chunks: Vec<(usize, &mut [u16])> = out
                .chunks_mut(chunk_u16)
                .enumerate()
                .map(|(i, c)| (i * rows_per_chunk, c))
                .collect();
            let queue = std::sync::Mutex::new(chunks.into_iter());
            let _ = next_y;
            std::thread::scope(|s| {
                for _ in 0..threads {
                    s.spawn(|| loop {
                        let next = { queue.lock().unwrap().next() };
                        let Some((y0, slice)) = next else { break };
                        render_rows(y0, slice);
                    });
                }
            });
        }

        (dw, dh, out)
    }

    /// Extracts an exact source rectangle `(x, y, w, h)` converted to Linear Display P3 `RGBA16F`
    /// into `out_rgba16f` (length `>= w * h * 4`). Used for 1:1 zoom ROI & 60MP tiled export.
    pub fn extract_linear_p3_roi_f16(
        &self,
        x: u32,
        y: u32,
        w: u32,
        h: u32,
        out_rgba16f: &mut [u16],
    ) -> Result<(), String> {
        if w == 0 || h == 0 {
            return Err("empty ROI".into());
        }
        if x.checked_add(w).is_none_or(|end| end > self.info.width)
            || y.checked_add(h).is_none_or(|end| end > self.info.height)
        {
            return Err("ROI out of bounds".into());
        }
        let needed = (w as usize)
            .checked_mul(h as usize)
            .and_then(|p| p.checked_mul(4))
            .ok_or("ROI size overflow")?;
        if out_rgba16f.len() < needed {
            return Err("output ROI buffer too small".into());
        }

        let t = color_tables();
        let primaries = self.info.primaries;
        let transfer = self.info.transfer;
        let sw = self.info.width as usize;
        let x0 = x as usize;
        let y0 = y as usize;
        let w_u = w as usize;
        let h_u = h as usize;
        let out_slice = &mut out_rgba16f[..needed];

        let convert_rows = |local_y_start: usize, dst_slice: &mut [u16]| {
            let row_count = dst_slice.len() / (w_u * 4);
            for ly in 0..row_count {
                let sy = y0 + local_y_start + ly;
                let src_row_off = sy * sw + x0;
                let dst_row = &mut dst_slice[ly * w_u * 4..(ly + 1) * w_u * 4];
                for lx in 0..w_u {
                    let rgb = self.read_rgb16(src_row_off + lx);
                    let p3 = rgb16_pixel_to_linear_p3(t, rgb, primaries, transfer);
                    let off = lx * 4;
                    dst_row[off] = f32_to_f16(p3[0]);
                    dst_row[off + 1] = f32_to_f16(p3[1]);
                    dst_row[off + 2] = f32_to_f16(p3[2]);
                    dst_row[off + 3] = F16_ONE;
                }
            }
        };

        let threads = default_threads();
        if threads <= 1 || (w_u * h_u) < 32_768 {
            convert_rows(0, out_slice);
        } else {
            let rows_per_chunk = (h_u / (threads * 4)).max(16);
            let chunk_u16 = rows_per_chunk * w_u * 4;
            let chunks: Vec<(usize, &mut [u16])> = out_slice
                .chunks_mut(chunk_u16)
                .enumerate()
                .map(|(i, c)| (i * rows_per_chunk, c))
                .collect();
            let queue = std::sync::Mutex::new(chunks.into_iter());
            std::thread::scope(|s| {
                for _ in 0..threads {
                    s.spawn(|| loop {
                        let next = { queue.lock().unwrap().next() };
                        let Some((ly0, slice)) = next else { break };
                        convert_rows(ly0, slice);
                    });
                }
            });
        }
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::color::{PRIMARIES_BT2020, PRIMARIES_BT709, f16_to_f32};
    use std::path::PathBuf;

    fn sample_path(name: &str) -> PathBuf {
        PathBuf::from(env!("CARGO_MANIFEST_DIR"))
            .join("../../heic-android-audit/samples")
            .join(name)
    }

    #[test]
    fn f16_roundtrip_and_sanitization() {
        for &val in &[0.0f32, -0.05, 0.001, 0.26496, 1.0, 1.12, 5.1729, 100.0] {
            let h = f32_to_f16(val);
            let back = f16_to_f32(h);
            assert!(back.is_finite(), "val={val} -> back={back}");
            let tol = (val.abs() * 0.002).max(1e-4);
            assert!(
                (back - val).abs() <= tol,
                "f16 mismatch for {val}: got {back}"
            );
        }
        assert_eq!(f32_to_f16(f32::NAN), 0);
        assert_eq!(f16_to_f32(f32_to_f16(f32::INFINITY)), 65504.0);
        assert_eq!(f16_to_f32(f32_to_f16(f32::NEG_INFINITY)), -65504.0);
    }

    #[test]
    fn heif_container_detection() {
        let hlg = std::fs::read(sample_path("hif422hlg.HIF")).unwrap();
        assert!(is_heif_container(&hlg[..64]));
        assert!(!is_heif_container(b"\xFF\xD8\xFF\xE0\x00\x10JFIF\x00\x01\x01\x00\x00\x01"));
        assert!(!is_heif_container(b"short"));
    }

    #[test]
    fn probes_and_decodes_all_real_60mp_samples() {
        for (name, expected_chroma, expected_hlg, expected_primaries) in [
            ("hif420.HIF", 1, 0, PRIMARIES_BT709),
            ("hif422.HIF", 2, 0, PRIMARIES_BT709),
            ("hif422hlg.HIF", 2, 1, PRIMARIES_BT2020),
        ] {
            let bytes = std::fs::read(sample_path(name)).expect("sample HIF required");
            let info = probe_bytes(&bytes).expect("probe must succeed");
            assert_eq!(info.width, 9504);
            assert_eq!(info.height, 6336);
            assert_eq!(info.bit_depth, 10);
            assert_eq!(info.chroma, expected_chroma);
            assert_eq!(info.is_hlg, expected_hlg);
            assert_eq!(info.primaries, expected_primaries);
            assert_eq!(info.has_exif, 1, "{name} should report EXIF");

            let decoded = decode_raw(&bytes).expect("decode_raw must succeed");
            assert_eq!(decoded.rgb16.len(), 9504 * 6336 * 6);
            assert!(
                decoded.exif_tiff.starts_with(b"II*\0")
                    || decoded.exif_tiff.starts_with(b"MM\0*"),
                "{name} EXIF TIFF header invalid"
            );

            let (pw, ph, proxy) = decoded.build_linear_p3_proxy_f16(2560);
            assert_eq!(pw, 2560);
            assert_eq!(ph, 1707);
            assert_eq!(proxy.len(), (pw as usize) * (ph as usize) * 4);

            let mut max_luma = 0.0f32;
            for px in proxy.chunks_exact(4) {
                let r = f16_to_f32(px[0]);
                let g = f16_to_f32(px[1]);
                let b = f16_to_f32(px[2]);
                let a = f16_to_f32(px[3]);
                assert!(r.is_finite() && g.is_finite() && b.is_finite());
                assert_eq!(a, 1.0);
                let luma = 0.2289746 * r + 0.6917385 * g + 0.0792869 * b;
                if luma > max_luma {
                    max_luma = luma;
                }
            }
            if expected_hlg != 0 {
                assert!(
                    max_luma > 1.5,
                    "{name} HLG proxy must preserve HDR > 1.5 headroom, got {max_luma}"
                );
            } else {
                assert!(
                    max_luma <= 1.05 && max_luma > 0.1,
                    "{name} SDR proxy max luma={max_luma}"
                );
            }

            let mut roi = vec![0u16; 512 * 512 * 4];
            decoded
                .extract_linear_p3_roi_f16(1000, 1000, 512, 512, &mut roi)
                .expect("ROI extract must succeed");
            assert_eq!(roi[3], F16_ONE);
        }
    }

    #[test]
    fn validates_declared_size_against_sps_for_grid_and_single_items() {
        assert!(validate_declared_vs_sps((320, 212), (320, 212), false).is_ok());
        assert!(validate_declared_vs_sps((320, 212), (320, 256), false).is_ok());
        assert!(validate_declared_vs_sps((1616, 1080), (1664, 1088), false).is_ok());
        assert!(validate_declared_vs_sps((100, 100), (163, 163), false).is_ok());

        assert!(validate_declared_vs_sps((0, 212), (320, 256), false).is_err());
        assert!(validate_declared_vs_sps((321, 212), (320, 256), false).is_err());
        assert!(validate_declared_vs_sps((320, 257), (320, 256), false).is_err());
        assert!(validate_declared_vs_sps((320, 192), (320, 256), false).is_err());

        assert!(validate_declared_vs_sps((3200, 2112), (3200, 2112), true).is_ok());
        assert!(validate_declared_vs_sps((3192, 2112), (3200, 2112), true).is_err());
    }

    #[test]
    fn decodes_single_item_ctb_padded_hif_and_rejects_invalid_bounds() {
        for (name, exp_w, exp_h, exp_chroma, exp_thumb) in [
            ("HEIF_THUMBNAIL_1_DSC06963.HIF.bin", 320u32, 212u32, 1u32, None),
            ("HEIF_THUMBNAIL_2_DSC06959.HIF.bin", 212u32, 320u32, 1u32, None),
            (
                "HEIF_SCREENNAIL_1_DSC06949.HIF.bin",
                1080u32,
                1616u32,
                2u32,
                Some((212u32, 320u32)),
            ),
            (
                "HEIF_SCREENNAIL_2_DSC06948.HIF.bin",
                1616u32,
                1080u32,
                2u32,
                Some((320u32, 212u32)),
            ),
        ] {
            let bytes = std::fs::read(sample_path(name)).expect("preview sample required");
            let info = probe_bytes(&bytes).expect("must probe CTB-padded single-item HIF");
            assert_eq!((info.width, info.height), (exp_w, exp_h));
            assert_eq!(info.bit_depth, 10);
            assert_eq!(info.chroma, exp_chroma);
            assert_eq!(info.is_hlg, 1);
            assert_eq!(info.primaries, PRIMARIES_BT2020);
            assert_eq!((info.grid_rows, info.grid_columns), (1, 1));

            let decoded = decode_raw(&bytes).expect("must decode CTB-padded single-item HIF");
            assert_eq!(decoded.rgb16.len(), (exp_w as usize) * (exp_h as usize) * 6);

            let thumb = decode_thumbnail_rgba8(&bytes).expect("thumbnail decode must succeed");
            match exp_thumb {
                Some((tw, th)) => {
                    let (got_w, got_h, rgba) = thumb.expect("embedded thumbnail expected");
                    assert_eq!((got_w, got_h), (tw, th), "cropped thumbnail size mismatch for {name}");
                    assert_eq!(rgba.len(), (tw as usize) * (th as usize) * 4);
                }
                None => assert!(thumb.is_none()),
            }
        }

        // Negative real-sample checks on HEIF_THUMBNAIL_1 (SPS 320x256, ispe 320x212):
        let base = std::fs::read(sample_path("HEIF_THUMBNAIL_1_DSC06963.HIF.bin")).unwrap();
        let needle = [
            b'i', b's', b'p', b'e', 0, 0, 0, 0,
            0x00, 0x00, 0x01, 0x40, // 320
            0x00, 0x00, 0x00, 0xd4, // 212
        ];
        let pos = base
            .windows(needle.len())
            .position(|w| w == needle)
            .expect("thumbnail ispe box");

        let mut oversized = base.clone();
        oversized[pos + 8..pos + 12].copy_from_slice(&321u32.to_be_bytes());
        assert!(probe_bytes(&oversized).is_err());

        let mut overpadded = base.clone();
        overpadded[pos + 12..pos + 16].copy_from_slice(&192u32.to_be_bytes());
        assert_eq!(probe_bytes(&overpadded).unwrap_err(), "SPS padding exceeds CTB bound");

        // Grid tile padding must remain rejected even when < 64 px.
        let mut grid = std::fs::read(sample_path("hif422.HIF")).unwrap();
        let tile_needle = [
            b'i', b's', b'p', b'e', 0, 0, 0, 0,
            0x00, 0x00, 0x0c, 0x80, // 3200
            0x00, 0x00, 0x08, 0x40, // 2112
        ];
        let tile_pos = grid
            .windows(tile_needle.len())
            .position(|w| w == tile_needle)
            .expect("grid tile ispe box");
        grid[tile_pos + 8..tile_pos + 12].copy_from_slice(&3192u32.to_be_bytes());
        assert_eq!(probe_bytes(&grid).unwrap_err(), "SPS and tile size differ");
    }

    #[test]
    fn thumbnail_decode_works_when_present() {
        let bytes = std::fs::read(sample_path("hif422hlg.HIF")).unwrap();
        let ctx = Context::open(&bytes).unwrap();
        let info = probe_bytes(&bytes).unwrap();
        let thumb = decode_thumbnail_rgba8(&bytes).unwrap();
        if info.has_thumbnail != 0 {
            let thmb_id = find_thumbnail_item(&ctx).unwrap();
            let props = ctx.props(thmb_id).unwrap();
            let (cw, ch) = ctx.coded_size(thmb_id, &props).unwrap();
            let (exp_w, exp_h) =
                heic_rs::transform::transformed_size(cw, ch, &props.transforms).unwrap();
            let (tw, th, rgba) = thumb.expect("has_thumbnail=1 should yield RGBA8");
            assert_eq!((tw, th), (exp_w, exp_h), "embedded thumbnail must be cropped to ispe");
            assert_eq!(rgba.len(), (tw as usize) * (th as usize) * 4);
            // Verify last row is not uniform CTB padding.
            let last_row = &rgba[((th as usize - 1) * (tw as usize) * 4)..];
            let first_px = &last_row[0..4];
            assert!(last_row.chunks_exact(4).any(|px| px != first_px));
        }
    }
}
