#[cfg(test)] use std::path::PathBuf;
use heic_rs::{context::Context, props::colr::Nclx, ChromaFormat};
use std::{ffi::{c_char,CString},cell::RefCell,panic::{catch_unwind,AssertUnwindSafe},sync::{OnceLock,atomic::{AtomicBool,Ordering}}};

#[derive(Debug, Default, Clone, Copy, PartialEq)]
#[repr(C)]
pub struct HifInfo {
    pub width: u32,
    pub height: u32,
    pub bit_depth: u32,
    pub chroma: u32,
    pub hlg: u32,
    pub primaries: u32,
    pub grid_rows: u32,
    pub grid_columns: u32,
    pub tile_width: u32,
    pub tile_height: u32,
}

pub const PRIMARIES_BT709: u32 = 1;
pub const PRIMARIES_BT2020: u32 = 9;
pub const PRIMARIES_DISPLAY_P3: u32 = 12;
pub const GAINMAP_MAX_RATIO_CAP: f32 = 4.0;
pub const GAINMAP_MIN_RATIO_THRESHOLD: f32 = 1.25;
pub const GAINMAP_MIN_LONG_EDGE: u32 = 512;

pub fn uses_display_p3(info: &HifInfo) -> bool {
    info.hlg != 0 || info.primaries == PRIMARIES_BT2020 || info.primaries == PRIMARIES_DISPLAY_P3
}

pub fn should_generate_gainmap(info: &HifInfo) -> bool {
    info.hlg != 0 && info.width.max(info.height) > GAINMAP_MIN_LONG_EDGE
}

pub const MAX_INPUT: usize = 128 * 1024 * 1024;
pub const MAX_PIXELS: u64 = 80_000_000;
const MAX_TILE_PIXELS:u64=16_000_000;
const MAX_TILE_COUNT:usize=64;
const MAX_SINGLE_ITEM_CTB_PADDING: u32 = 64;

// This reservation survives decoding and is released only with the RGB16 buffer.
// Admission fails immediately, so one live decoder cannot deadlock another.
struct DecodeReservation(&'static AtomicBool);
impl DecodeReservation {
    fn acquire(slot:&'static AtomicBool)->Result<Self,String>{
        slot.compare_exchange(false,true,Ordering::AcqRel,Ordering::Acquire)
            .map(|_|Self(slot)).map_err(|_|"another decoded image is still live".into())
    }
}
impl Drop for DecodeReservation {fn drop(&mut self){self.0.store(false,Ordering::Release);}}
static DECODE_SLOT:AtomicBool=AtomicBool::new(false);

fn check_coded_size(width:u32,height:u32,total:&mut u64)->Result<(),String>{
    let pixels=u64::from(width)*u64::from(height);
    if width==0 || height==0 || width>8192 || height>8192 || pixels>MAX_TILE_PIXELS {
        return Err("coded tile size limit".into());
    }
    *total=total.checked_add(pixels).ok_or("tile pixel overflow")?;
    if *total>MAX_PIXELS {return Err("total coded tile pixel limit".into());}
    Ok(())
}

fn validate_declared_vs_sps(declared: (u32, u32), actual: (u32, u32), is_grid: bool) -> Result<(), String> {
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

fn preflight_tiles(ctx:&Context<'_>,p:&heic_rs::ImageInfo)->Result<(),String>{
    if u64::from(p.coded_width)*u64::from(p.coded_height)>MAX_PIXELS {return Err("coded output pixel limit".into());}
    let derivation=ctx.grid(ctx.meta.primary).map_err(|e|e.to_string())?;
    let tiles=if let Some((g,ids))=&derivation {
        if (g.output_width,g.output_height)!=(p.coded_width,p.coded_height) {return Err("grid and primary size differ".into());}
        ids.clone()
    } else {vec![ctx.meta.primary]};
    if tiles.is_empty() || tiles.len()>MAX_TILE_COUNT {return Err("tile count limit".into());}
    let mut total=0;
    let mut first=None;
    for id in tiles {
        let props=ctx.props(id).map_err(|e|e.to_string())?;
        let hvcc=props.hvcc.as_ref().ok_or("tile hvcC missing")?;
        let data=ctx.item_data(id).map_err(|e|e.to_string())?;
        let slices=hvcc.split_nals(&data).map_err(|e|e.to_string())?;
        let (cw,ch,actual)=heic_rs::hevc::preflight_still(&hvcc.parameter_sets(),&slices).map_err(|e|e.to_string())?;
        check_coded_size(cw,ch,&mut total)?;
        if !matches!(actual.bit_depth,8|10) || !matches!(actual.chroma,ChromaFormat::Yuv420|ChromaFormat::Yuv422) {
            return Err("unsupported coded pixel format".into());
        }
        let declared=ctx.coded_size(id,&props).map_err(|e|e.to_string())?;
        validate_declared_vs_sps(declared, (actual.width, actual.height), derivation.is_some())?;
        if (p.bit_depth,p.chroma)!=(actual.bit_depth,actual.chroma) {return Err("SPS and primary pixel format differ".into());}
        let key=(actual.width,actual.height,actual.bit_depth,actual.chroma);
        if first.is_some_and(|v|v!=key) {return Err("inconsistent tile geometry or format".into());}
        first=Some(key);
    }
    if let Some((g,_))=derivation {
        let (tw,th,_,_)=first.ok_or("no tiles")?;
        let (w,h)=(u64::from(g.output_width),u64::from(g.output_height));
        let (cols,rows)=(u64::from(g.columns),u64::from(g.rows));
        // Only the final column/row may overhang the output. Repeated tiles
        // still count separately against the coded budget above.
        if w<=u64::from(tw)*(cols-1) || w>u64::from(tw)*cols || h<=u64::from(th)*(rows-1) || h>u64::from(th)*rows {
            return Err("grid footprint is inconsistent".into());
        }
    }
    Ok(())
}

fn encoded_color(ctx: &Context<'_>) -> Result<Nclx, String> {
    let primary = ctx.props(ctx.meta.primary).map_err(|e| e.to_string())?;
    if let Some(nclx) = primary.nclx { return Ok(nclx); }
    if let Some((_, tiles)) = ctx.grid(ctx.meta.primary).map_err(|e| e.to_string())? {
        if let Some(&first) = tiles.first() {
            if let Some(nclx) = ctx.props(first).map_err(|e| e.to_string())?.nclx { return Ok(nclx); }
        }
    }
    Ok(Nclx::default())
}

pub fn probe_bytes(bytes: &[u8]) -> Result<HifInfo, String> {
    if bytes.is_empty() || bytes.len() > MAX_INPUT { return Err("input size limit".into()); }
    let p = heic_rs::probe(bytes).map_err(|e| e.to_string())?;
    if p.width == 0 || p.height == 0 || u64::from(p.width) * u64::from(p.height) > MAX_PIXELS {
        return Err("pixel limit".into());
    }
    let ctx = Context::open(bytes).map_err(|e| e.to_string())?;
    preflight_tiles(&ctx, &p)?;
    let color = encoded_color(&ctx)?;
    if !matches!(color.transfer, 1 | 2 | 13 | 18) { return Err("unsupported transfer curve".into()); }
    let chroma = match p.chroma { ChromaFormat::Monochrome => 0, ChromaFormat::Yuv420 => 1,
        ChromaFormat::Yuv422 => 2, ChromaFormat::Yuv444 => 3 };
    let g = p.grid;
    Ok(HifInfo { width:p.width, height:p.height, bit_depth:p.bit_depth.into(), chroma,
        hlg:u32::from(color.transfer == 18), primaries:u32::from(color.primaries),
        grid_rows:g.map_or(1, |g|g.rows), grid_columns:g.map_or(1, |g|g.columns),
        tile_width:g.map_or(p.width, |g|g.tile_width), tile_height:g.map_or(p.height, |g|g.tile_height) })
}

pub struct Decoded {
    pub info: HifInfo,
    pub pixels: Vec<u8>,
    pub gainmap_png: Vec<u8>,
    pub gainmap_max_ratio: f32,
    tone_mapped: bool,
    _reservation: Option<DecodeReservation>,
}
pub fn decode_bytes(bytes: &[u8]) -> Result<Decoded, String> {
    let reservation=DecodeReservation::acquire(&DECODE_SLOT)?;
    let info=probe_bytes(bytes)?;
    let mut options=heic_rs::DecodeOptions::default().with_layout(heic_rs::PixelLayout::Rgb16)
        .with_max_pixels(Some(MAX_PIXELS)).with_alpha(false);
    let threads = std::thread::available_parallelism()
        .map(|n| n.get().clamp(2, 6))
        .unwrap_or(4);
    options.threads = Some(threads);
    let mut image=heic_rs::decode(bytes,&options).map_err(|e|e.to_string())?;
    if (image.width,image.height)!=(info.width,info.height) { return Err("decoded dimensions differ from metadata".into()); }
    let (gainmap_png, gainmap_max_ratio) = if info.hlg != 0 {
        let gm = if should_generate_gainmap(&info) {
            build_hlg_gainmap_png_with_threads(info.width, info.height, &image.data, threads)
        } else {
            (Vec::new(), 1.0)
        };
        transform_hlg_to_p3_in_place(&mut image.data, threads);
        gm
    } else if info.primaries == PRIMARIES_BT2020 {
        transform_bt2020_sdr_to_p3_in_place(&mut image.data, threads);
        (Vec::new(), 1.0)
    } else {
        (Vec::new(), 1.0)
    };
    Ok(Decoded{info,pixels:image.data,gainmap_png,gainmap_max_ratio,tone_mapped:true,_reservation:Some(reservation)})
}

// ITU-R BT.2100 / BT.2408 luminance-driven HLG viewing & Gainmap parameters:
// gamma=1.15 gives vivid contrast without ACES's dark-toe crush or per-channel hue shift;
// diffuse white (HLG 0.75, E=0.26496256) maps to 1.12 linear; Display P3 linear luminance Y
// drives a C1 rational shoulder above 0.35, followed by constant-hue gamut projection toward
// neutral anchor (0.70 * y_out) so complementary-color borders (e.g. blue sky vs orange foliage)
// never develop white cutout halos while preserving saturated sky and sunset hues.
const HLG_OOTF_GAMMA: f32 = 1.15;
const HLG_WHITE_TARGET: f32 = 1.12;
const HLG_DIFFUSE_WHITE_LINEAR: f32 = 0.26496256;
const HLG_SHOULDER_KNEE: f32 = 0.35;
const HLG_SHOULDER_HEAD: f32 = 1.0 - HLG_SHOULDER_KNEE;
const HLG_GAMUT_ANCHOR: f32 = 0.70;
const P3_YR: f32 = 0.2289746;
const P3_YG: f32 = 0.6917385;
const P3_YB: f32 = 0.0792869;

// Direct-indexed LUTs (zero per-pixel expf()/powf()):
// inverse (256 KiB) + srgb_oetf (128 KiB) fit in ARM64 per-core L2/shared L3, while
// ootf_gain (64 KiB) stays resident in L1D/L2 cache; the C1 rational shoulder needs no LUT.
const OOTF_N: usize = 16384;

struct HlgTables {
    inverse: Vec<f32>,
    ootf_gain: Vec<f32>,
    srgb_eotf: Vec<f32>,
    srgb_oetf: Vec<u16>,
}
static HLG_TABLES: OnceLock<Box<HlgTables>> = OnceLock::new();
fn hlg_tables() -> &'static HlgTables {
    HLG_TABLES.get_or_init(|| {
        let mut inverse = Vec::with_capacity(65536);
        let mut srgb_eotf = Vec::with_capacity(65536);
        let mut srgb_oetf = Vec::with_capacity(65536);
        for i in 0..=65535 {
            let v = i as f32 / 65535.0;
            inverse.push(if v <= 0.5 {
                v * v / 3.0
            } else {
                (((v - 0.55991073) / 0.17883277).exp() + 0.28466892) / 12.0
            });
            srgb_eotf.push(if v <= 0.04045 { v / 12.92 } else { ((v + 0.055) / 1.055).powf(2.4) });
            let o = if v <= 0.0031308 { 12.92 * v } else { 1.055 * v.powf(1.0 / 2.4) - 0.055 };
            srgb_oetf.push((o.clamp(0.0, 1.0) * 65535.0 + 0.5) as u16);
        }
        let hdr_scale = HLG_WHITE_TARGET / HLG_DIFFUSE_WHITE_LINEAR.powf(HLG_OOTF_GAMMA);
        let gamma_m1 = HLG_OOTF_GAMMA - 1.0;
        let mut ootf_gain = Vec::with_capacity(OOTF_N);
        for i in 0..OOTF_N {
            let s = i as f32 / (OOTF_N - 1) as f32;
            let y = s * s;
            ootf_gain.push(if y > 0.0 { y.powf(gamma_m1) * hdr_scale } else { 0.0 });
        }
        Box::new(HlgTables {
            inverse,
            ootf_gain,
            srgb_eotf,
            srgb_oetf,
        })
    })
}

#[inline(always)]
fn hlg_inverse_u16(t: &HlgTables, v: u16) -> f32 {
    t.inverse[v as usize]
}

#[inline(always)]
fn srgb_oetf_u16(t: &HlgTables, v: f32) -> u16 {
    let idx = ((v.clamp(0.0, 1.0) * 65535.0 + 0.5) as usize).min(65535);
    t.srgb_oetf[idx]
}

// BT.2020 Linear (D65) -> Display P3 Linear (D65).
#[inline(always)]
fn bt2020_to_p3(r:f32, g:f32, b:f32) -> [f32;3] {
    [
         1.343578*r - 0.282180*g - 0.061399*b,
        -0.065297*r + 1.075788*g - 0.010490*b,
         0.002822*r - 0.019598*g + 1.016777*b,
    ]
}

// Luminance-driven C1 rational shoulder + constant-hue neutral-anchor gamut projection.
// Returns (sdr_p3_linear, hdr_p3_luminance).
#[inline(always)]
fn p3_hdr_to_sdr_luma_gamut(hdr: [f32; 3]) -> ([f32; 3], f32) {
    let y = (P3_YR * hdr[0] + P3_YG * hdr[1] + P3_YB * hdr[2]).max(0.0);
    if y <= 1e-7 {
        return ([0.0, 0.0, 0.0], 0.0);
    }
    let y_out = if y <= HLG_SHOULDER_KNEE {
        y
    } else {
        let d = y - HLG_SHOULDER_KNEE;
        HLG_SHOULDER_KNEE + HLG_SHOULDER_HEAD * d / (d + HLG_SHOULDER_HEAD)
    };
    let s = y_out / y;
    let c = [hdr[0] * s, hdr[1] * s, hdr[2] * s];

    let a = (y_out * HLG_GAMUT_ANCHOR).clamp(0.0, 1.0);
    let mut frac = 1.0_f32;
    let max_c = c[0].max(c[1]).max(c[2]);
    if max_c > 1.0 && max_c > a {
        frac = frac.min((1.0 - a) / (max_c - a));
    }
    let min_c = c[0].min(c[1]).min(c[2]);
    if min_c < 0.0 && a > min_c {
        frac = frac.min(a / (a - min_c));
    }
    frac = frac.clamp(0.0, 1.0);
    let sdr = [
        (a + frac * (c[0] - a)).clamp(0.0, 1.0),
        (a + frac * (c[1] - a)).clamp(0.0, 1.0),
        (a + frac * (c[2] - a)).clamp(0.0, 1.0),
    ];
    (sdr, y)
}

// Luminance-driven BT.2100 HLG -> Display P3 linear SDR + exact post-gamut-map Gainmap ratio.
#[inline(always)]
fn hlg_linear_to_p3_sdr_and_ratio(t:&HlgTables, r:f32, g:f32, b:f32) -> ([f32;3], f32) {
    let y2020=(0.2627*r+0.6780*g+0.0593*b).clamp(0.0,1.0);
    let ootf_idx = ((y2020.sqrt() * (OOTF_N - 1) as f32 + 0.5) as usize).min(OOTF_N - 1);
    let ootf = t.ootf_gain[ootf_idx];
    let p3=bt2020_to_p3(r,g,b);
    let hdr=[p3[0]*ootf, p3[1]*ootf, p3[2]*ootf];
    let (sdr, y_hdr) = p3_hdr_to_sdr_luma_gamut(hdr);
    if y_hdr <= 1e-7 {
        (sdr, 1.0)
    } else {
        let y_sdr = (P3_YR * sdr[0] + P3_YG * sdr[1] + P3_YB * sdr[2]).max(1e-6);
        let ratio = (y_hdr / y_sdr).clamp(1.0, GAINMAP_MAX_RATIO_CAP);
        (sdr, ratio)
    }
}

#[inline(always)]
fn hlg_to_sdr_with_tables(t: &HlgTables, rgb: [u16; 3]) -> [u16; 3] {
    let r = t.inverse[rgb[0] as usize];
    let g = t.inverse[rgb[1] as usize];
    let b = t.inverse[rgb[2] as usize];
    let y2020 = (0.2627 * r + 0.6780 * g + 0.0593 * b).clamp(0.0, 1.0);
    let ootf_idx = ((y2020.sqrt() * (OOTF_N - 1) as f32 + 0.5) as usize).min(OOTF_N - 1);
    let ootf = t.ootf_gain[ootf_idx];
    let p3 = bt2020_to_p3(r, g, b);
    let (sdr, _) = p3_hdr_to_sdr_luma_gamut([p3[0] * ootf, p3[1] * ootf, p3[2] * ootf]);
    [
        srgb_oetf_u16(t, sdr[0]),
        srgb_oetf_u16(t, sdr[1]),
        srgb_oetf_u16(t, sdr[2]),
    ]
}

#[inline(always)]
fn bt2020_sdr_to_p3_with_tables(t: &HlgTables, rgb: [u16; 3]) -> [u16; 3] {
    let r = t.srgb_eotf[rgb[0] as usize];
    let g = t.srgb_eotf[rgb[1] as usize];
    let b = t.srgb_eotf[rgb[2] as usize];
    let linear = bt2020_to_p3(r, g, b);
    [
        srgb_oetf_u16(t, linear[0]),
        srgb_oetf_u16(t, linear[1]),
        srgb_oetf_u16(t, linear[2]),
    ]
}

fn transform_rgb16_in_place<F: Fn(&HlgTables, [u16; 3]) -> [u16; 3] + Sync>(
    pixels: &mut [u8],
    threads: usize,
    f: F,
) {
    let t = hlg_tables();
    let total_pixels = pixels.len() / 6;
    let work = |chunk: &mut [u8]| {
        for p in chunk.chunks_exact_mut(6) {
            let rgb = [
                u16::from_ne_bytes([p[0], p[1]]),
                u16::from_ne_bytes([p[2], p[3]]),
                u16::from_ne_bytes([p[4], p[5]]),
            ];
            let out = f(t, rgb);
            p[0..2].copy_from_slice(&out[0].to_ne_bytes());
            p[2..4].copy_from_slice(&out[1].to_ne_bytes());
            p[4..6].copy_from_slice(&out[2].to_ne_bytes());
        }
    };
    if threads <= 1 || total_pixels < 4096 {
        work(pixels);
        return;
    }
    // Dynamic small-chunk work queue prevents big.LITTLE stragglers on mobile SoCs.
    let chunk_bytes = (65536usize.min(total_pixels.div_ceil(threads * 4).max(1024))) * 6;
    let queue = std::sync::Mutex::new(pixels.chunks_mut(chunk_bytes));
    std::thread::scope(|s| {
        for _ in 0..threads {
            s.spawn(|| {
                loop {
                    let next = { queue.lock().unwrap().next() };
                    let Some(chunk) = next else { break; };
                    work(chunk);
                }
            });
        }
    });
}

fn transform_hlg_to_p3_in_place(pixels: &mut [u8], threads: usize) {
    transform_rgb16_in_place(pixels, threads, hlg_to_sdr_with_tables);
}

fn transform_bt2020_sdr_to_p3_in_place(pixels: &mut [u8], threads: usize) {
    transform_rgb16_in_place(pixels, threads, bt2020_sdr_to_p3_with_tables);
}

pub fn hlg_to_sdr(rgb:[u16;3]) -> [u16;3] {
    hlg_to_sdr_with_tables(hlg_tables(), rgb)
}

pub fn bt2020_sdr_to_p3(rgb:[u16;3]) -> [u16;3] {
    bt2020_sdr_to_p3_with_tables(hlg_tables(), rgb)
}

pub fn hlg_gain_ratio_from_linear_bt2020(r:f32, g:f32, b:f32) -> f32 {
    let t=hlg_tables();
    hlg_linear_to_p3_sdr_and_ratio(t,r,g,b).1
}

pub fn encode_gain_ratio_u8(ratio:f32, max_ratio:f32) -> u8 {
    if !(max_ratio>1.0) || !(ratio>1.0) { return 0; }
    let norm=(ratio.clamp(1.0,max_ratio).log2()/max_ratio.log2()).clamp(0.0,1.0);
    (norm*255.0+0.5).clamp(0.0,255.0) as u8
}

// Slice-by-4 CRC32 tables (4 KiB total) for fast single-pass PNG IDAT checksums.
const CRC32_TABLES: [[u32; 256]; 4] = {
    let mut tables = [[0u32; 256]; 4];
    let mut i = 0;
    while i < 256 {
        let mut c = i as u32;
        let mut k = 0;
        while k < 8 {
            c = if (c & 1) != 0 { 0xEDB88320 ^ (c >> 1) } else { c >> 1 };
            k += 1;
        }
        tables[0][i] = c;
        i += 1;
    }
    let mut i = 0;
    while i < 256 {
        let mut c = tables[0][i];
        let mut t = 1;
        while t < 4 {
            c = tables[0][(c & 0xff) as usize] ^ (c >> 8);
            tables[t][i] = c;
            t += 1;
        }
        i += 1;
    }
    tables
};

fn crc32_update(mut crc: u32, data: &[u8]) -> u32 {
    let mut chunks = data.chunks_exact(4);
    for chunk in &mut chunks {
        crc ^= u32::from_le_bytes([chunk[0], chunk[1], chunk[2], chunk[3]]);
        crc = CRC32_TABLES[3][(crc & 0xff) as usize]
            ^ CRC32_TABLES[2][((crc >> 8) & 0xff) as usize]
            ^ CRC32_TABLES[1][((crc >> 16) & 0xff) as usize]
            ^ CRC32_TABLES[0][(crc >> 24) as usize];
    }
    for &b in chunks.remainder() {
        crc = CRC32_TABLES[0][((crc ^ u32::from(b)) & 0xff) as usize] ^ (crc >> 8);
    }
    crc
}

fn write_png_chunk(out: &mut Vec<u8>, tag: &[u8; 4], data: &[u8]) {
    out.extend_from_slice(&(data.len() as u32).to_be_bytes());
    out.extend_from_slice(tag);
    out.extend_from_slice(data);
    let mut crc = 0xFFFF_FFFFu32;
    crc = crc32_update(crc, tag);
    crc = crc32_update(crc, data);
    out.extend_from_slice(&(!crc).to_be_bytes());
}

// Encodes an 8-bit grayscale image as an uncompressed (zlib stored-block) PNG
// in a single preallocated buffer (zero intermediate raw/zlib copies).
// Skia's SkPngCodec decodes PNG color_type=0 as SkEncodedInfo::kGray_Color ->
// SkColorType::kGray_8 (ALPHA_8), hitting Android's single-channel Gainmap fast path
// with zero external compression crates.
pub fn encode_gray8_png(width: u32, height: u32, gray: &[u8]) -> Vec<u8> {
    assert_eq!(gray.len(), (width as usize) * (height as usize));
    let w = width as usize;
    let raw_len = (height as usize) * (w + 1);
    let num_blocks = raw_len.div_ceil(65535).max(1);
    let zlib_len = 2 + raw_len + num_blocks * 5 + 4;

    let mut png = Vec::with_capacity(8 + 25 + 12 + zlib_len + 12);
    png.extend_from_slice(&[0x89, b'P', b'N', b'G', 0x0D, 0x0A, 0x1A, 0x0A]);
    let mut ihdr = [0u8; 13];
    ihdr[0..4].copy_from_slice(&width.to_be_bytes());
    ihdr[4..8].copy_from_slice(&height.to_be_bytes());
    ihdr[8] = 8; // bit depth
    ihdr[9] = 0; // grayscale
    write_png_chunk(&mut png, b"IHDR", &ihdr);

    // Stream IDAT stored-deflate blocks directly into `png` while computing Adler-32.
    png.extend_from_slice(&(zlib_len as u32).to_be_bytes());
    let idat_tag_start = png.len();
    png.extend_from_slice(b"IDAT");
    png.push(0x78);
    png.push(0x01);

    let mut s1: u32 = 1;
    let mut s2: u32 = 0;
    let mut adler_rem: usize = 5552;
    let mut raw_rem = raw_len;
    let mut block_rem: usize = 0;

    let mut emit_bytes = |mut slice: &[u8]| {
        while !slice.is_empty() {
            if block_rem == 0 {
                let blen = raw_rem.min(65535);
                let is_last = blen == raw_rem;
                png.push(if is_last { 0x01 } else { 0x00 });
                let len16 = blen as u16;
                png.extend_from_slice(&len16.to_le_bytes());
                png.extend_from_slice(&(!len16).to_le_bytes());
                block_rem = blen;
            }
            let take = slice.len().min(block_rem);
            let part = &slice[..take];
            png.extend_from_slice(part);
            let mut p = part;
            while !p.is_empty() {
                let n = p.len().min(adler_rem);
                for &b in &p[..n] {
                    s1 += u32::from(b);
                    s2 += s1;
                }
                adler_rem -= n;
                if adler_rem == 0 {
                    s1 %= 65521;
                    s2 %= 65521;
                    adler_rem = 5552;
                }
                p = &p[n..];
            }
            block_rem -= take;
            raw_rem -= take;
            slice = &slice[take..];
        }
    };

    if raw_len == 0 {
        png.extend_from_slice(&[0x01, 0x00, 0x00, 0xFF, 0xFF]);
    } else {
        for row in gray.chunks_exact(w) {
            emit_bytes(&[0u8]);
            emit_bytes(row);
        }
    }
    s1 %= 65521;
    s2 %= 65521;
    png.extend_from_slice(&((s2 << 16) | s1).to_be_bytes());
    let idat_crc = !crc32_update(0xFFFF_FFFF, &png[idat_tag_start..]);
    png.extend_from_slice(&idat_crc.to_be_bytes());
    write_png_chunk(&mut png, b"IEND", &[]);
    png
}

pub fn gainmap_dimensions(width: u32, height: u32) -> (u32, u32, u32) {
    let mut step = 1u32;
    while width.max(height) / step > 1280 {
        step *= 2;
    }
    ((width / step).max(1), (height / step).max(1), step)
}

pub fn build_hlg_gainmap_png(width: u32, height: u32, pixels: &[u8]) -> (Vec<u8>, f32) {
    build_hlg_gainmap_png_with_threads(width, height, pixels, 1)
}

fn build_hlg_gainmap_png_with_threads(
    width: u32,
    height: u32,
    pixels: &[u8],
    threads: usize,
) -> (Vec<u8>, f32) {
    if width == 0 || height == 0 || pixels.len() < (width as usize) * (height as usize) * 6 {
        return (Vec::new(), 1.0);
    }
    let t = hlg_tables();
    let (gw, gh, step) = gainmap_dimensions(width, height);
    let gw_usize = gw as usize;
    let gh_usize = gh as usize;
    let count = gw_usize * gh_usize;
    let mut ratios = vec![1.0f32; count];
    let row_bytes = (width as usize) * 6;
    let (offsets_buf, offsets_len): ([(u32, u32); 4], usize) = if step >= 4 {
        let q1 = step / 4;
        let q3 = (step * 3) / 4;
        ([(q1, q1), (q3, q1), (q1, q3), (q3, q3)], 4)
    } else if step >= 2 {
        ([(0, 0), (1, 0), (0, 1), (1, 1)], 4)
    } else {
        ([(0, 0), (0, 0), (0, 0), (0, 0)], 1)
    };
    let offsets = &offsets_buf[..offsets_len];
    let inv_n = 1.0 / (offsets_len as f32);
    let hist_scale = 255.0 / (GAINMAP_MAX_RATIO_CAP - 1.0);

    let process_band = |start_gy: usize, out_band: &mut [f32]| -> ([u32; 256], f32) {
        let mut local_hist = [0u32; 256];
        let mut local_peak = 1.0f32;
        for (rel_y, out_row) in out_band.chunks_exact_mut(gw_usize).enumerate() {
            let gy = (start_gy + rel_y) as u32;
            let base_y = gy * step;
            for gx in 0..gw {
                let base_x = gx * step;
                let mut sr = 0.0f32;
                let mut sg = 0.0f32;
                let mut sb = 0.0f32;
                for &(ox, oy) in offsets {
                    let x = (base_x + ox).min(width - 1) as usize;
                    let y = (base_y + oy).min(height - 1) as usize;
                    let idx = y * row_bytes + x * 6;
                    let r16 = u16::from_ne_bytes([pixels[idx], pixels[idx + 1]]);
                    let g16 = u16::from_ne_bytes([pixels[idx + 2], pixels[idx + 3]]);
                    let b16 = u16::from_ne_bytes([pixels[idx + 4], pixels[idx + 5]]);
                    sr += hlg_inverse_u16(t, r16);
                    sg += hlg_inverse_u16(t, g16);
                    sb += hlg_inverse_u16(t, b16);
                }
                let ratio = hlg_linear_to_p3_sdr_and_ratio(t, sr * inv_n, sg * inv_n, sb * inv_n).1;
                out_row[gx as usize] = ratio;
                if ratio > local_peak { local_peak = ratio; }
                let bin = (((ratio - 1.0) * hist_scale + 0.5) as usize).min(255);
                local_hist[bin] += 1;
            }
        }
        (local_hist, local_peak)
    };

    let (hist, peak_ratio) = if threads <= 1 || count < 16384 {
        process_band(0, &mut ratios)
    } else {
        let rows_per_chunk = 32usize.min(gh_usize.div_ceil(threads).max(1));
        let chunk_elems = rows_per_chunk * gw_usize;
        let queue = std::sync::Mutex::new(ratios.chunks_mut(chunk_elems).enumerate());
        let partials: Vec<([u32; 256], f32)> = std::thread::scope(|s| {
            let mut handles = Vec::with_capacity(threads);
            for _ in 0..threads {
                handles.push(s.spawn(|| {
                    let mut worker_hist = [0u32; 256];
                    let mut worker_peak = 1.0f32;
                    loop {
                        let next = { queue.lock().unwrap().next() };
                        let Some((ci, band)) = next else { break; };
                        let (lh, lp) = process_band(ci * rows_per_chunk, band);
                        for (dst, &src) in worker_hist.iter_mut().zip(lh.iter()) {
                            *dst += src;
                        }
                        if lp > worker_peak { worker_peak = lp; }
                    }
                    (worker_hist, worker_peak)
                }));
            }
            handles.into_iter().map(|h| h.join().unwrap()).collect()
        });
        let mut total_hist = [0u32; 256];
        let mut total_peak = 1.0f32;
        for (lh, lp) in partials {
            for (dst, &src) in total_hist.iter_mut().zip(lh.iter()) {
                *dst += src;
            }
            if lp > total_peak { total_peak = lp; }
        }
        (total_hist, total_peak)
    };

    // Use a robust p99.9 peak on real photos so isolated hot pixels cannot inflate desiredRatio,
    // while small synthetic images use exact peak_ratio.
    let actual_max_ratio = if count >= 2000 {
        let target = (count * 999) / 1000;
        let mut acc = 0usize;
        let mut p999 = 1.0f32;
        for (bin, &c) in hist.iter().enumerate() {
            acc += c as usize;
            if acc >= target {
                p999 = 1.0 + (bin as f32 / 255.0) * (GAINMAP_MAX_RATIO_CAP - 1.0);
                break;
            }
        }
        p999.min(peak_ratio).clamp(1.0, GAINMAP_MAX_RATIO_CAP)
    } else {
        peak_ratio.clamp(1.0, GAINMAP_MAX_RATIO_CAP)
    };

    // Skip Gainmap injection when the photo has negligible HDR highlights to avoid
    // triggering COLOR_MODE_HDR headroom dimming for no visual gain.
    if actual_max_ratio < GAINMAP_MIN_RATIO_THRESHOLD {
        return (Vec::new(), 1.0);
    }

    // 4 KiB LUT replaces up to ~1M per-pixel libm log2f() calls with < 0.15 LSB quantization error.
    const GM_LUT_N: usize = 4096;
    let inv_log2_max = 1.0 / actual_max_ratio.log2();
    let span = actual_max_ratio - 1.0;
    let inv_span = (GM_LUT_N as f32) / span;
    let mut ratio_lut = [0u8; GM_LUT_N + 1];
    for (i, slot) in ratio_lut.iter_mut().enumerate() {
        let r = 1.0 + (i as f32 / GM_LUT_N as f32) * span;
        let norm = (r.log2() * inv_log2_max).clamp(0.0, 1.0);
        *slot = (norm * 255.0 + 0.5).clamp(0.0, 255.0) as u8;
    }
    ratio_lut[0] = 0;
    ratio_lut[GM_LUT_N] = 255;

    let mut gray = vec![0u8; count];
    for (out, &ratio) in gray.iter_mut().zip(ratios.iter()) {
        if ratio > 1.0 {
            let idx = (((ratio - 1.0) * inv_span + 0.5) as usize).min(GM_LUT_N);
            *out = ratio_lut[idx];
        }
    }
    (encode_gray8_png(gw, gh, &gray), actual_max_ratio)
}

// Bit-exact equivalent of ((v as u32 * 255 + 32767) / 65535) as u8 for all v in 0..=65535.
#[inline(always)]
fn q255_u16(v: u16) -> u8 {
    let u = v.saturating_add(128);
    ((u - (u >> 8)) >> 8) as u8
}

// Bit-exact equivalent of (v as u32 * m + 32767) / 65535 for all v in 0..=65535 and m <= 1023.
#[inline(always)]
fn quant_u16(v: u16, m: u32) -> u32 {
    let x = u32::from(v) * m + 32768;
    (x + (x >> 16)) >> 16
}

fn pack_rgb16_to_rgba8<const BGR: bool>(src: &[u8], dst: &mut [u8]) {
    let mut src_chunks = src.chunks_exact(48);
    let mut dst_chunks = dst.chunks_exact_mut(32);
    #[cfg(target_arch = "aarch64")]
    if (src.as_ptr() as usize) & 1 == 0 {
        use std::arch::aarch64::*;
        unsafe {
            let c128 = vdupq_n_u16(128);
            let alpha = vdup_n_u8(255);
            for (s, d) in src_chunks.by_ref().zip(dst_chunks.by_ref()) {
                let rgb = vld3q_u16(s.as_ptr() as *const u16);
                let r_u = vqaddq_u16(rgb.0, c128);
                let g_u = vqaddq_u16(rgb.1, c128);
                let b_u = vqaddq_u16(rgb.2, c128);
                let r8 = vshrn_n_u16::<8>(vsubq_u16(r_u, vshrq_n_u16::<8>(r_u)));
                let g8 = vshrn_n_u16::<8>(vsubq_u16(g_u, vshrq_n_u16::<8>(g_u)));
                let b8 = vshrn_n_u16::<8>(vsubq_u16(b_u, vshrq_n_u16::<8>(b_u)));
                let out = if BGR {
                    uint8x8x4_t(b8, g8, r8, alpha)
                } else {
                    uint8x8x4_t(r8, g8, b8, alpha)
                };
                vst4_u8(d.as_mut_ptr(), out);
            }
        }
    } else {
        for (s, d) in src_chunks.by_ref().zip(dst_chunks.by_ref()) {
            let s: &[u8; 48] = s.try_into().unwrap();
            let d: &mut [u8; 32] = d.try_into().unwrap();
            for k in 0..8 {
                let si = k * 6;
                let di = k * 4;
                let r = q255_u16(u16::from_ne_bytes([s[si], s[si + 1]]));
                let g = q255_u16(u16::from_ne_bytes([s[si + 2], s[si + 3]]));
                let b = q255_u16(u16::from_ne_bytes([s[si + 4], s[si + 5]]));
                if BGR {
                    d[di] = b; d[di + 1] = g; d[di + 2] = r; d[di + 3] = 255;
                } else {
                    d[di] = r; d[di + 1] = g; d[di + 2] = b; d[di + 3] = 255;
                }
            }
        }
    }
    #[cfg(not(target_arch = "aarch64"))]
    for (s, d) in src_chunks.by_ref().zip(dst_chunks.by_ref()) {
        let s: &[u8; 48] = s.try_into().unwrap();
        let d: &mut [u8; 32] = d.try_into().unwrap();
        for k in 0..8 {
            let si = k * 6;
            let di = k * 4;
            let r = q255_u16(u16::from_ne_bytes([s[si], s[si + 1]]));
            let g = q255_u16(u16::from_ne_bytes([s[si + 2], s[si + 3]]));
            let b = q255_u16(u16::from_ne_bytes([s[si + 4], s[si + 5]]));
            if BGR {
                d[di] = b; d[di + 1] = g; d[di + 2] = r; d[di + 3] = 255;
            } else {
                d[di] = r; d[di + 1] = g; d[di + 2] = b; d[di + 3] = 255;
            }
        }
    }
    for (p, out) in src_chunks
        .remainder()
        .chunks_exact(6)
        .zip(dst_chunks.into_remainder().chunks_exact_mut(4))
    {
        let r = q255_u16(u16::from_ne_bytes([p[0], p[1]]));
        let g = q255_u16(u16::from_ne_bytes([p[2], p[3]]));
        let b = q255_u16(u16::from_ne_bytes([p[4], p[5]]));
        if BGR {
            out[0] = b; out[1] = g; out[2] = r; out[3] = 255;
        } else {
            out[0] = r; out[1] = g; out[2] = b; out[3] = 255;
        }
    }
}

fn pack_rgb16_to_rgb565(src: &[u8], dst: &mut [u8]) {
    for (p, out) in src.chunks_exact(6).zip(dst.chunks_exact_mut(2)) {
        let r = quant_u16(u16::from_ne_bytes([p[0], p[1]]), 31);
        let g = quant_u16(u16::from_ne_bytes([p[2], p[3]]), 63);
        let b = quant_u16(u16::from_ne_bytes([p[4], p[5]]), 31);
        out.copy_from_slice(&((r << 11 | g << 5 | b) as u16).to_ne_bytes());
    }
}

fn pack_rgb16_to_rgba1010102(src: &[u8], dst: &mut [u8]) {
    for (p, out) in src.chunks_exact(6).zip(dst.chunks_exact_mut(4)) {
        let r = quant_u16(u16::from_ne_bytes([p[0], p[1]]), 1023);
        let g = quant_u16(u16::from_ne_bytes([p[2], p[3]]), 1023);
        let b = quant_u16(u16::from_ne_bytes([p[4], p[5]]), 1023);
        out.copy_from_slice(&(r | g << 10 | b << 20 | 3 << 30).to_ne_bytes());
    }
}

fn write_row_transformed<F: Fn(&HlgTables, [u16; 3]) -> [u16; 3]>(
    src: &[u8],
    format: u32,
    dst: &mut [u8],
    f: F,
) {
    let t = hlg_tables();
    let bpp = if format == 0 { 2 } else { 4 };
    for (p, out) in src.chunks_exact(6).zip(dst.chunks_exact_mut(bpp)) {
        let [r, g, b] = f(
            t,
            [
                u16::from_ne_bytes([p[0], p[1]]),
                u16::from_ne_bytes([p[2], p[3]]),
                u16::from_ne_bytes([p[4], p[5]]),
            ],
        );
        match format {
            0 => out.copy_from_slice(
                &((quant_u16(r, 31) << 11 | quant_u16(g, 63) << 5 | quant_u16(b, 31)) as u16)
                    .to_ne_bytes(),
            ),
            1 => out.copy_from_slice(&[q255_u16(r), q255_u16(g), q255_u16(b), 255]),
            2 => out.copy_from_slice(&[q255_u16(b), q255_u16(g), q255_u16(r), 255]),
            3 => out.copy_from_slice(
                &(quant_u16(r, 1023) | quant_u16(g, 1023) << 10 | quant_u16(b, 1023) << 20 | 3 << 30)
                    .to_ne_bytes(),
            ),
            _ => unreachable!(),
        }
    }
}

pub fn write_row(image:&Decoded, row:u32, format:u32, dst:&mut[u8]) -> Result<(),String> {
    let bpp=match format {0=>2,1..=3=>4,_=>return Err("unsupported output format".into())};
    let width = image.info.width as usize;
    if row>=image.info.height || dst.len()<width*bpp {return Err("row buffer bounds".into());}
    let start=row as usize*width*6;
    let src=&image.pixels[start..start+width*6];
    let dst=&mut dst[..width*bpp];
    if !image.tone_mapped {
        if image.info.hlg != 0 {
            write_row_transformed(src, format, dst, hlg_to_sdr_with_tables);
            return Ok(());
        }
        if image.info.primaries == PRIMARIES_BT2020 {
            write_row_transformed(src, format, dst, bt2020_sdr_to_p3_with_tables);
            return Ok(());
        }
    }
    match format {
        0 => pack_rgb16_to_rgb565(src, dst),
        1 => pack_rgb16_to_rgba8::<false>(src, dst),
        2 => pack_rgb16_to_rgba8::<true>(src, dst),
        3 => pack_rgb16_to_rgba1010102(src, dst),
        _ => unreachable!(),
    }
    Ok(())
}

thread_local! {static LAST_ERROR:RefCell<CString>=RefCell::new(CString::new("").unwrap());}
fn report_error(e:impl std::fmt::Display) {LAST_ERROR.with(|s|*s.borrow_mut()=CString::new(e.to_string().replace('\0'," ")).unwrap());}
#[unsafe(no_mangle)]
pub extern "C" fn sony_hif_last_error() -> *const c_char { LAST_ERROR.with(|s|s.borrow().as_ptr()) }

#[unsafe(no_mangle)]
pub unsafe extern "C" fn sony_hif_probe(data:*const u8,len:usize,out:*mut HifInfo) -> i32 {
    if data.is_null() || out.is_null() || len==0 || len>MAX_INPUT {report_error("invalid probe arguments");return -1;}
    match catch_unwind(AssertUnwindSafe(||probe_bytes(unsafe{std::slice::from_raw_parts(data,len)}))) {
        Ok(Ok(info))=>{unsafe{out.write(info)};0},Ok(Err(e))=>{report_error(e);-1},Err(_)=>{report_error("decoder panic contained");-1}
    }
}
#[unsafe(no_mangle)]
pub unsafe extern "C" fn sony_hif_decode(data:*const u8,len:usize) -> *mut Decoded {
    if data.is_null() || len==0 || len>MAX_INPUT {report_error("invalid decode arguments");return std::ptr::null_mut();}
    match catch_unwind(AssertUnwindSafe(||decode_bytes(unsafe{std::slice::from_raw_parts(data,len)}))) {
        Ok(Ok(image))=>Box::into_raw(Box::new(image)),Ok(Err(e))=>{report_error(e);std::ptr::null_mut()},
        Err(_)=>{report_error("decoder panic contained");std::ptr::null_mut()}
    }
}
#[unsafe(no_mangle)]
pub unsafe extern "C" fn sony_hif_row(image:*const Decoded,row:u32,format:u32,dst:*mut u8,len:usize) -> i32 {
    if image.is_null() || dst.is_null() {return -1;}
    match catch_unwind(AssertUnwindSafe(||write_row(unsafe{&*image},row,format,unsafe{std::slice::from_raw_parts_mut(dst,len)}))) {
        Ok(Ok(()))=>0,Ok(Err(e))=>{report_error(e);-1},Err(_)=>{report_error("row panic contained");-1}
    }
}
#[unsafe(no_mangle)]
pub unsafe extern "C" fn sony_hif_gainmap(
    image:*const Decoded,
    out_data:*mut *const u8,
    out_len:*mut usize,
    out_max_ratio:*mut f32,
) -> i32 {
    if image.is_null() || out_data.is_null() || out_len.is_null() || out_max_ratio.is_null() {return -1;}
    match catch_unwind(AssertUnwindSafe(|| {
        let img=unsafe{&*image};
        if img.gainmap_png.is_empty() || !(img.gainmap_max_ratio > 1.0) {
            unsafe{out_data.write(std::ptr::null());out_len.write(0);out_max_ratio.write(1.0);}
            0
        } else {
            unsafe{out_data.write(img.gainmap_png.as_ptr());out_len.write(img.gainmap_png.len());out_max_ratio.write(img.gainmap_max_ratio);}
            1
        }
    })) {
        Ok(code)=>code,Err(_)=>{report_error("gainmap panic contained");-1}
    }
}
#[unsafe(no_mangle)]
pub unsafe extern "C" fn sony_hif_free(image:*mut Decoded) {if !image.is_null(){drop(unsafe{Box::from_raw(image)});}}

#[cfg(test)]
pub fn sample_path(name: &str) -> PathBuf {
    std::env::var_os("SONY_HIF_SAMPLES").map(PathBuf::from).unwrap_or_else(||
        PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("../../heic-android-audit/samples")
    ).join(name)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn verify_gray8_png(png: &[u8], expected_w: u32, expected_h: u32) -> Vec<u8> {
        assert!(png.len() > 8 + 25 + 12 + 12);
        assert_eq!(&png[0..8], &[0x89, b'P', b'N', b'G', 0x0D, 0x0A, 0x1A, 0x0A]);
        let mut pos = 8usize;
        let mut seen_ihdr = false;
        let mut seen_iend = false;
        let mut zlib = Vec::new();
        while pos < png.len() {
            let len = u32::from_be_bytes(png[pos..pos + 4].try_into().unwrap()) as usize;
            let tag = &png[pos + 4..pos + 8];
            let data = &png[pos + 8..pos + 8 + len];
            let crc_read = u32::from_be_bytes(png[pos + 8 + len..pos + 12 + len].try_into().unwrap());
            let crc_calc = !crc32_update(crc32_update(0xFFFF_FFFF, tag), data);
            assert_eq!(crc_read, crc_calc, "PNG chunk CRC mismatch for {:?}", std::str::from_utf8(tag));
            match tag {
                b"IHDR" => {
                    assert_eq!(len, 13);
                    assert_eq!(u32::from_be_bytes(data[0..4].try_into().unwrap()), expected_w);
                    assert_eq!(u32::from_be_bytes(data[4..8].try_into().unwrap()), expected_h);
                    assert_eq!(data[8], 8, "bit depth must be 8");
                    assert_eq!(data[9], 0, "color type must be 0 (Grayscale for SkColorType::kGray_8)");
                    assert_eq!(&data[10..13], &[0, 0, 0]);
                    seen_ihdr = true;
                }
                b"IDAT" => zlib.extend_from_slice(data),
                b"IEND" => {
                    assert_eq!(len, 0);
                    seen_iend = true;
                }
                _ => panic!("unexpected chunk"),
            }
            pos += 12 + len;
        }
        assert!(seen_ihdr && seen_iend && pos == png.len());
        // Verify RFC 1950 zlib header + stored deflate blocks + Adler-32.
        assert!(zlib.len() >= 6);
        assert_eq!(zlib[0], 0x78);
        assert_eq!(((u16::from(zlib[0]) << 8) | u16::from(zlib[1])) % 31, 0);
        let mut zpos = 2usize;
        let mut raw = Vec::new();
        loop {
            let hdr = zlib[zpos];
            assert_eq!(hdr & 0xfe, 0, "expected stored deflate block");
            let blen = u16::from_le_bytes([zlib[zpos + 1], zlib[zpos + 2]]);
            let bnlen = u16::from_le_bytes([zlib[zpos + 3], zlib[zpos + 4]]);
            assert_eq!(blen, !bnlen);
            zpos += 5;
            raw.extend_from_slice(&zlib[zpos..zpos + blen as usize]);
            zpos += blen as usize;
            if (hdr & 1) != 0 { break; }
        }
        assert_eq!(zpos + 4, zlib.len());
        let adler_read = u32::from_be_bytes(zlib[zpos..zpos + 4].try_into().unwrap());
        let (mut s1, mut s2) = (1u32, 0u32);
        for &b in &raw {
            s1 = (s1 + u32::from(b)) % 65521;
            s2 = (s2 + s1) % 65521;
        }
        assert_eq!(adler_read, (s2 << 16) | s1, "Adler-32 mismatch");
        assert_eq!(raw.len(), (expected_h as usize) * (expected_w as usize + 1));
        let mut pixels = Vec::with_capacity((expected_w as usize) * (expected_h as usize));
        for row in raw.chunks_exact(expected_w as usize + 1) {
            assert_eq!(row[0], 0);
            pixels.extend_from_slice(&row[1..]);
        }
        pixels
    }

    #[test]
    fn probes_real_sony_primary_and_grid() {
        for (name, chroma, hlg, primaries) in [
            ("hif420.HIF", 1, 0, PRIMARIES_BT709),
            ("hif422.HIF", 2, 0, PRIMARIES_BT709),
            ("hif422hlg.HIF", 2, 1, PRIMARIES_BT2020),
        ] {
            let bytes = std::fs::read(sample_path(name)).expect("Sony sample required");
            let got = probe_bytes(&bytes).expect("must probe the primary Sony image");
            assert_eq!(got, HifInfo { width: 9504, height: 6336, bit_depth: 10, chroma, hlg, primaries,
                grid_rows: 3, grid_columns: 3, tile_width: 3200, tile_height: 2112 });
            assert_eq!(uses_display_p3(&got), hlg != 0);
        }
    }

    #[test]
    fn malformed_input_is_an_error() {
        assert!(probe_bytes(b"not a HEIF image").is_err());
    }

    #[test]
    fn validates_declared_size_against_sps_for_grid_and_single_items() {
        // Single-item CTB-padded previews (no HEVC conformance crop window):
        assert!(validate_declared_vs_sps((320, 212), (320, 212), false).is_ok());
        assert!(validate_declared_vs_sps((320, 212), (320, 256), false).is_ok());
        assert!(validate_declared_vs_sps((1616, 1080), (1664, 1088), false).is_ok());
        assert!(validate_declared_vs_sps((100, 100), (163, 163), false).is_ok());

        // Single-item negative bounds: zero, ispe > SPS, or padding >= 64 (max HEVC CTB size).
        assert!(validate_declared_vs_sps((0, 212), (320, 256), false).is_err());
        assert!(validate_declared_vs_sps((320, 0), (320, 256), false).is_err());
        assert!(validate_declared_vs_sps((321, 212), (320, 256), false).is_err());
        assert!(validate_declared_vs_sps((320, 257), (320, 256), false).is_err());
        assert!(validate_declared_vs_sps((320, 192), (320, 256), false).is_err());
        assert!(validate_declared_vs_sps((256, 212), (320, 256), false).is_err());

        // Grid tiles must remain strictly equal to SPS dimensions.
        assert!(validate_declared_vs_sps((3200, 2112), (3200, 2112), true).is_ok());
        assert!(validate_declared_vs_sps((3192, 2112), (3200, 2112), true).is_err());
        assert!(validate_declared_vs_sps((3200, 2104), (3200, 2112), true).is_err());

        // Small HLG thumbnails skip Gainmap generation while staying Display P3; screennails/primaries keep Gainmap.
        let thumb_land = HifInfo { width: 320, height: 212, hlg: 1, primaries: PRIMARIES_BT2020, ..Default::default() };
        let thumb_port = HifInfo { width: 212, height: 320, hlg: 1, primaries: PRIMARIES_BT2020, ..Default::default() };
        let at_limit = HifInfo { width: 512, height: 340, hlg: 1, primaries: PRIMARIES_BT2020, ..Default::default() };
        let above_limit = HifInfo { width: 513, height: 340, hlg: 1, primaries: PRIMARIES_BT2020, ..Default::default() };
        let screennail = HifInfo { width: 1080, height: 1616, hlg: 1, primaries: PRIMARIES_BT2020, ..Default::default() };
        let sdr_screennail = HifInfo { width: 1616, height: 1080, hlg: 0, primaries: PRIMARIES_BT709, ..Default::default() };
        assert!(uses_display_p3(&thumb_land) && !should_generate_gainmap(&thumb_land));
        assert!(uses_display_p3(&thumb_port) && !should_generate_gainmap(&thumb_port));
        assert!(!should_generate_gainmap(&at_limit));
        assert!(should_generate_gainmap(&above_limit));
        assert!(uses_display_p3(&screennail) && should_generate_gainmap(&screennail));
        assert!(!uses_display_p3(&sdr_screennail) && !should_generate_gainmap(&sdr_screennail));
    }

    #[test]
    fn rejects_grid_tile_ispe_padding_even_within_ctb_bound() {
        let mut bytes = std::fs::read(sample_path("hif422.HIF")).unwrap();
        let needle = [
            b'i', b's', b'p', b'e', 0, 0, 0, 0,
            0x00, 0x00, 0x0c, 0x80, // 3200
            0x00, 0x00, 0x08, 0x40, // 2112
        ];
        let pos = bytes
            .windows(needle.len())
            .position(|w| w == needle)
            .expect("grid tile 3200x2112 ispe box");
        // Shrink tile ispe width by 8 px (< 64): must still fail for grid tiles.
        bytes[pos + 8..pos + 12].copy_from_slice(&3192u32.to_be_bytes());
        assert_eq!(probe_bytes(&bytes).unwrap_err(), "SPS and tile size differ");
    }

    #[test]
    fn decodes_creators_preview_samples_cropped_rotated_and_color_mapped() {
        let cases = [
            ("HEIF_THUMBNAIL_1_DSC06963.HIF.bin", 320u32, 212u32, 1u32, false),
            ("HEIF_THUMBNAIL_2_DSC06959.HIF.bin", 212u32, 320u32, 1u32, false),
            ("HEIF_SCREENNAIL_1_DSC06949.HIF.bin", 1080u32, 1616u32, 2u32, true),
            ("HEIF_SCREENNAIL_2_DSC06948.HIF.bin", 1616u32, 1080u32, 2u32, true),
        ];
        for (name, exp_w, exp_h, exp_chroma, allow_gainmap) in cases {
            let bytes = std::fs::read(sample_path(name)).expect("Creators preview sample required");
            let probed = probe_bytes(&bytes).expect("must probe CTB-padded Sony preview");
            assert_eq!(
                probed,
                HifInfo {
                    width: exp_w,
                    height: exp_h,
                    bit_depth: 10,
                    chroma: exp_chroma,
                    hlg: 1,
                    primaries: PRIMARIES_BT2020,
                    grid_rows: 1,
                    grid_columns: 1,
                    tile_width: exp_w,
                    tile_height: exp_h,
                },
                "unexpected probe metadata for {name}"
            );
            let decoded = decode_bytes(&bytes).expect("must decode CTB-padded Sony preview");
            assert_eq!(decoded.info, probed);
            assert_eq!(decoded.pixels.len(), (exp_w as usize) * (exp_h as usize) * 6);
            assert!(uses_display_p3(&decoded.info));

            // Verify scanline packing across first and last rows and ensure the cropped bottom/right edge
            // contains real image variation rather than solid (16,16,16) CTB video-black padding.
            let mut row_rgba = vec![0u8; (exp_w as usize) * 4];
            write_row(&decoded, 0, 1, &mut row_rgba).unwrap();
            write_row(&decoded, exp_h - 1, 1, &mut row_rgba).unwrap();
            let first_px = &row_rgba[0..4];
            assert!(
                row_rgba.chunks_exact(4).any(|px| px != first_px),
                "last row of {name} looks like uniform solid padding: {first_px:?}"
            );

            if !allow_gainmap {
                assert!(decoded.gainmap_png.is_empty(), "{name} thumbnail must skip Gainmap");
                assert_eq!(decoded.gainmap_max_ratio, 1.0);
            } else if !decoded.gainmap_png.is_empty() {
                let (gw, gh, _) = gainmap_dimensions(exp_w, exp_h);
                verify_gray8_png(&decoded.gainmap_png, gw, gh);
                assert!(
                    (GAINMAP_MIN_RATIO_THRESHOLD..=GAINMAP_MAX_RATIO_CAP)
                        .contains(&decoded.gainmap_max_ratio),
                    "unexpected gainmap ratio for {name}: {}",
                    decoded.gainmap_max_ratio
                );
            }
        }

        // Negative real-sample checks on HEIF_THUMBNAIL_1 (coded SPS 320x256, ispe 320x212):
        let base = std::fs::read(sample_path("HEIF_THUMBNAIL_1_DSC06963.HIF.bin")).unwrap();
        let needle = [
            b'i', b's', b'p', b'e', 0, 0, 0, 0,
            0x00, 0x00, 0x01, 0x40, // 320
            0x00, 0x00, 0x00, 0xd4, // 212
        ];
        let pos = base
            .windows(needle.len())
            .position(|w| w == needle)
            .expect("thumbnail 320x212 ispe box");

        // 1. ispe > SPS (321x212) must be rejected by both probe_bytes and heic_rs::decode.
        let mut oversized = base.clone();
        oversized[pos + 8..pos + 12].copy_from_slice(&321u32.to_be_bytes());
        assert!(probe_bytes(&oversized).is_err());
        let opts = heic_rs::DecodeOptions::default()
            .with_layout(heic_rs::PixelLayout::Rgb16)
            .with_alpha(false);
        assert!(heic_rs::decode(&oversized, &opts).is_err());

        // 2. Padding == 64 (ispe 320x192 vs SPS 320x256) must be rejected by probe_bytes.
        let mut overpadded = base.clone();
        overpadded[pos + 12..pos + 16].copy_from_slice(&192u32.to_be_bytes());
        assert_eq!(probe_bytes(&overpadded).unwrap_err(), "SPS padding exceeds CTB bound");
    }

    #[test]
    fn rejects_grid_payload_that_disagrees_with_primary_size() {
        let mut bytes=std::fs::read(sample_path("hif422.HIF")).unwrap();
        let ctx=Context::open(&bytes).unwrap();
        let data=ctx.item_data(ctx.meta.primary).unwrap();
        let offset=data.as_ptr() as usize-bytes.as_ptr() as usize;
        assert!(offset<bytes.len());
        // Sony's 16-bit grid output width becomes 1 while ispe still says 9504.
        assert_eq!(data[1]&1,0);
        drop(data);drop(ctx);
        bytes[offset+4..offset+6].copy_from_slice(&1u16.to_be_bytes());
        assert!(probe_bytes(&bytes).is_err(),"inconsistent grid must fail before pixel allocation");
    }

    #[test]
    fn preflights_the_last_tile_not_only_the_first() {
        let mut bytes=std::fs::read(sample_path("hif422.HIF")).unwrap();
        let offset={
            let ctx=Context::open(&bytes).unwrap();
            let (_,ids)=ctx.grid(ctx.meta.primary).unwrap().unwrap();
            let id=*ids.last().unwrap();
            let props=ctx.props(id).unwrap();
            let data=ctx.item_data(id).unwrap();
            let nals=props.hvcc.unwrap().split_nals(&data).unwrap();
            nals[0].as_ptr() as usize-bytes.as_ptr() as usize
        };
        // Corrupt only the last coded tile, leaving container metadata intact.
        bytes[offset]|=0x80;
        assert!(heic_rs::probe(&bytes).is_ok());
        assert!(probe_bytes(&bytes).is_err());
    }

    #[test]
    fn coded_budget_counts_references_and_uncropped_sps_dimensions() {
        let mut total=0;
        for _ in 0..11 {check_coded_size(3200,2112,&mut total).unwrap();}
        assert!(check_coded_size(3200,2112,&mut total).is_err());
        assert!(check_coded_size(8192,8192,&mut 0).is_err());
        assert!(check_coded_size(16384,64,&mut 0).is_err());
    }

    #[test]
    fn actual_sps_dimensions_are_rejected_before_picture_allocation() {
        use heic_rs::hevc::{synth,preflight_still};
        let sets=[synth::to_nal(32,&synth::build_vps()),
            synth::to_nal(33,&synth::build_sps(16384,8192,2,10)),
            synth::to_nal(34,&synth::build_pps())];
        let params:Vec<&[u8]>=sets.iter().map(|v|v.as_slice()).collect();
        // The deliberately incomplete slice provides only PPS selection bits.
        // Preflight reads its SPS without allocating/decoding a huge picture.
        let slice=synth::to_nal(19,&[0xa0]);
        let (cw,ch,info)=preflight_still(&params,&[&slice]).unwrap();
        assert_eq!((cw,ch,info.width,info.height),(16384,8192,16384,8192));
        assert!(check_coded_size(cw,ch,&mut 0).is_err());
    }

    #[test]
    fn live_reservation_fails_fast_and_recovers_after_drop() {
        static SLOT:AtomicBool=AtomicBool::new(false);
        let first=DecodeReservation::acquire(&SLOT).unwrap();
        assert!(DecodeReservation::acquire(&SLOT).is_err());
        drop(first);
        assert!(DecodeReservation::acquire(&SLOT).is_ok());
        assert!(DecodeReservation::acquire(&SLOT).is_ok());
    }

    #[test]
    fn packs_android_pixel_formats_and_checks_row_bounds() {
        let pixels = [65535u16, 0, 32768].into_iter().flat_map(u16::to_ne_bytes).collect();
        let image=Decoded{
            info:HifInfo{width:1,height:1,primaries:PRIMARIES_BT709,..Default::default()},
            pixels,gainmap_png:Vec::new(),gainmap_max_ratio:1.0,tone_mapped:false,_reservation:None,
        };
        let mut dst=[0u8;4];
        write_row(&image,0,1,&mut dst).unwrap(); assert_eq!(dst,[255,0,128,255]);
        write_row(&image,0,2,&mut dst).unwrap(); assert_eq!(dst,[128,0,255,255]);
        write_row(&image,0,3,&mut dst).unwrap();
        assert_eq!(u32::from_ne_bytes(dst), 1023 | (512 << 20) | (3 << 30));
        write_row(&image,0,0,&mut dst[..2]).unwrap(); assert_eq!(u16::from_ne_bytes([dst[0],dst[1]]), 0xf810);
        assert!(write_row(&image,1,1,&mut dst).is_err());
        assert!(write_row(&image,0,1,&mut dst[..3]).is_err());
        assert!(write_row(&image,0,99,&mut dst).is_err());
    }

    #[test]
    fn hlg_p3_viewing_transform_is_finite_neutral_monotonic_and_preserves_warm_hue() {
        assert_eq!(hlg_to_sdr([0;3]),[0;3]);
        let mid=hlg_to_sdr([32768;3]);
        assert!((37500..39000).contains(&mid[0]),"HLG 0.5 through Display P3 BT.2100 curve: {mid:?}");
        assert!(mid.iter().max().unwrap()-mid.iter().min().unwrap() < 4, "neutral gray drift: {mid:?}");
        let mut previous=0;
        for v in (0..=65535).step_by(1024) { let out=hlg_to_sdr([v;3]); assert!(out[0]>=previous); previous=out[0]; }
        // Warm sunset highlight (HLG BT.2020 [195, 164, 109]): verify exact linear hue angle
        // (R-G)/(G-B) is preserved across luminance shoulder + constant-hue gamut projection
        // (no per-channel ACES shift toward pale yellow).
        let t = hlg_tables();
        let sunset_hlg = [50115u16, 42148, 28013];
        let lin2020 = sunset_hlg.map(|v| hlg_inverse_u16(t, v));
        let p3_raw = bt2020_to_p3(lin2020[0], lin2020[1], lin2020[2]);
        let (p3_sdr, ratio) = hlg_linear_to_p3_sdr_and_ratio(t, lin2020[0], lin2020[1], lin2020[2]);
        let expected_hue = (p3_raw[0] - p3_raw[1]) / (p3_raw[1] - p3_raw[2]);
        let actual_hue = (p3_sdr[0] - p3_sdr[1]) / (p3_sdr[1] - p3_sdr[2]);
        assert!((actual_hue - expected_hue).abs() < 1e-4, "warm sunset hue shifted: {expected_hue} -> {actual_hue}");
        assert!(ratio > 1.25 && ratio < 2.2, "sunset highlight should have HDR ratio > 1.25, got {ratio}");
        // Complementary-color sky/tree border regression (DSC06607.HIF):
        // averaging bright blue sky [0.89, 1.48, 2.10] and sunlit orange tree [1.34, 1.00, 0.75]
        // must produce a smooth luminance transition without a max(R,G,B) white cutout halo.
        let (sdr_sky, _) = p3_hdr_to_sdr_luma_gamut([0.89, 1.48, 2.10]);
        let (sdr_mid, _) = p3_hdr_to_sdr_luma_gamut([1.115, 1.24, 1.425]);
        let (sdr_tree, _) = p3_hdr_to_sdr_luma_gamut([1.34, 1.00, 0.75]);
        let y_sky = P3_YR * sdr_sky[0] + P3_YG * sdr_sky[1] + P3_YB * sdr_sky[2];
        let y_mid = P3_YR * sdr_mid[0] + P3_YG * sdr_mid[1] + P3_YB * sdr_mid[2];
        let y_tree = P3_YR * sdr_tree[0] + P3_YG * sdr_tree[1] + P3_YB * sdr_tree[2];
        assert!(
            y_mid <= y_sky.max(y_tree) + 0.03,
            "complementary border halo detected: sky={y_sky:.3} mid={y_mid:.3} tree={y_tree:.3}"
        );
        // Pure saturated BT.2020 green in Display P3 preserves strong green dominance under constant-hue mapping.
        let green = hlg_to_sdr([0, 49152, 0]);
        assert!(green[1] > 40000 && green[0] == 0 && green[1] > green[2] * 2);
        // Non-HLG BT.2020 -> Display P3 preserves neutral gray accurately.
        let gray_p3 = bt2020_sdr_to_p3([32768; 3]);
        assert!(gray_p3.iter().max().unwrap() - gray_p3.iter().min().unwrap() <= 2);
        assert!((gray_p3[0] as i32 - 32768).abs() <= 2);
    }

    #[test]
    fn hlg_gainmap_png_dimensions_curve_dynamic_ratio_and_ffi_contract() {
        assert_eq!(gainmap_dimensions(9504, 6336), (1188, 792, 8));
        assert_eq!(gainmap_dimensions(4000, 3000), (1000, 750, 4));
        assert_eq!(gainmap_dimensions(640, 480), (640, 480, 1));

        // 1. Full-range ramp HLG 0.0 -> 1.0 reaches GAINMAP_MAX_RATIO_CAP (4.0).
        let (w, h) = (16u32, 4u32);
        let mut pixels = Vec::with_capacity((w * h * 6) as usize);
        for _y in 0..h {
            for x in 0..w {
                let v = ((x as u32 * 65535) / (w - 1)) as u16;
                for _c in 0..3 { pixels.extend_from_slice(&v.to_ne_bytes()); }
            }
        }
        let (png, max_ratio) = build_hlg_gainmap_png(w, h, &pixels);
        assert_eq!(max_ratio, GAINMAP_MAX_RATIO_CAP);
        let gray = verify_gray8_png(&png, w, h);
        // Shadows and midtones below shoulder knee stay at 0; peak white hits 255; monotonic across ramp.
        assert_eq!(gray[0], 0);
        assert_eq!(gray[8], 0); // v = 0.53
        assert!(gray[12] > 60, "HLG 0.80 highlight must have strong gainmap weight: {}", gray[12]);
        assert_eq!(gray[15], 255);
        for x in 1..w as usize {
            assert!(gray[x] >= gray[x - 1], "gainmap must be monotonic: {:?}", &gray[..w as usize]);
        }

        // 2. Moderate-highlight image (peak HLG = 0.80) gets dynamic maxRatio (~1.53, < 2.0)
        //    AND still normalizes its brightest pixel to g8 = 255 (full 8-bit precision).
        let mut mod_pixels = Vec::with_capacity((w * h * 6) as usize);
        for _y in 0..h {
            for x in 0..w {
                let v = ((x as u32 * 52428) / (w - 1)) as u16; // 0.0 -> 0.80
                for _c in 0..3 { mod_pixels.extend_from_slice(&v.to_ne_bytes()); }
            }
        }
        let (mod_png, mod_ratio) = build_hlg_gainmap_png(w, h, &mod_pixels);
        assert!(
            mod_ratio > 1.35 && mod_ratio < 2.15,
            "moderate highlight photo should report dynamic maxRatio, got {mod_ratio}"
        );
        let mod_gray = verify_gray8_png(&mod_png, w, h);
        assert_eq!(mod_gray[0], 0);
        assert_eq!(mod_gray[15], 255);

        // 3. Flat/low-highlight HLG photo (max HLG = 0.55) omits Gainmap completely
        //    so MIUI Gallery stays in Display P3 SDR without flash-dimming into COLOR_MODE_HDR.
        let mut flat_pixels = Vec::with_capacity((w * h * 6) as usize);
        for _y in 0..h {
            for x in 0..w {
                let v = ((x as u32 * 36044) / (w - 1)) as u16; // 0.0 -> 0.55
                for _c in 0..3 { flat_pixels.extend_from_slice(&v.to_ne_bytes()); }
            }
        }
        let (flat_png, flat_ratio) = build_hlg_gainmap_png(w, h, &flat_pixels);
        assert!(flat_png.is_empty(), "low-highlight HLG photo must skip gainmap");
        assert_eq!(flat_ratio, 1.0);

        // 4. Verify FFI export for both HLG (present) and non-HLG/flat (absent).
        let hlg_img = Decoded {
            info: HifInfo { width: w, height: h, hlg: 1, primaries: PRIMARIES_BT2020, ..Default::default() },
            pixels: Vec::new(), gainmap_png: png, gainmap_max_ratio: max_ratio, tone_mapped: true, _reservation: None,
        };
        let sdr_img = Decoded {
            info: HifInfo { width: w, height: h, hlg: 0, primaries: PRIMARIES_BT709, ..Default::default() },
            pixels: Vec::new(), gainmap_png: Vec::new(), gainmap_max_ratio: 1.0, tone_mapped: true, _reservation: None,
        };
        let mut ptr: *const u8 = std::ptr::null();
        let mut len: usize = 0;
        let mut ratio: f32 = 0.0;
        assert_eq!(unsafe { sony_hif_gainmap(&hlg_img, &mut ptr, &mut len, &mut ratio) }, 1);
        assert!(!ptr.is_null() && len == hlg_img.gainmap_png.len() && ratio == GAINMAP_MAX_RATIO_CAP);
        assert_eq!(unsafe { sony_hif_gainmap(&sdr_img, &mut ptr, &mut len, &mut ratio) }, 0);
        assert!(ptr.is_null() && len == 0 && ratio == 1.0);
        assert_eq!(unsafe { sony_hif_gainmap(std::ptr::null(), &mut ptr, &mut len, &mut ratio) }, -1);
    }

    #[test]
    fn fast_quantizers_are_bit_exact_for_all_u16_values() {
        for v in 0..=65535u16 {
            let v32 = u32::from(v);
            assert_eq!(q255_u16(v) as u32, (v32 * 255 + 32767) / 65535, "q255 mismatch at {v}");
            for m in [31u32, 63, 255, 1023] {
                assert_eq!(quant_u16(v, m), (v32 * m + 32767) / 65535, "quant mismatch at v={v} m={m}");
            }
        }
    }

    #[test]
    fn l1_hlg_luts_match_exact_bt2100_reference_and_parallel_equals_serial() {
        let hdr_scale = HLG_WHITE_TARGET / HLG_DIFFUSE_WHITE_LINEAR.powf(HLG_OOTF_GAMMA);
        let gamma_m1 = HLG_OOTF_GAMMA - 1.0;
        let exact_hlg_to_sdr = |rgb: [u16; 3]| -> [u16; 3] {
            let lin = rgb.map(|c| {
                let v = c as f32 / 65535.0;
                if v <= 0.5 { v * v / 3.0 } else { (((v - 0.55991073) / 0.17883277).exp() + 0.28466892) / 12.0 }
            });
            let y2020 = (0.2627 * lin[0] + 0.6780 * lin[1] + 0.0593 * lin[2]).clamp(0.0, 1.0);
            let ootf = if y2020 > 0.0 { y2020.powf(gamma_m1) * hdr_scale } else { 0.0 };
            let p3 = bt2020_to_p3(lin[0], lin[1], lin[2]);
            let (sdr, _) = p3_hdr_to_sdr_luma_gamut([p3[0] * ootf, p3[1] * ootf, p3[2] * ootf]);
            sdr.map(|v| {
                let c = v.clamp(0.0, 1.0);
                let o = if c <= 0.0031308 { 12.92 * c } else { 1.055 * c.powf(1.0 / 2.4) - 0.055 };
                (o.clamp(0.0, 1.0) * 65535.0 + 0.5) as u16
            })
        };
        let mut max_u16_diff = 0i32;
        let mut max_u8_diff = 0i32;
        for r in (0..=65535u32).step_by(2048) {
            for g in (0..=65535u32).step_by(4096) {
                for b in (0..=65535u32).step_by(4096) {
                    let rgb = [r.min(65535) as u16, g.min(65535) as u16, b.min(65535) as u16];
                    let got = hlg_to_sdr(rgb);
                    let ref_v = exact_hlg_to_sdr(rgb);
                    for c in 0..3 {
                        max_u16_diff = max_u16_diff.max((got[c] as i32 - ref_v[c] as i32).abs());
                        max_u8_diff = max_u8_diff.max((q255_u16(got[c]) as i32 - q255_u16(ref_v[c]) as i32).abs());
                    }
                }
            }
        }
        assert!(max_u16_diff <= 16, "HLG LUT u16 drift too high: {max_u16_diff}");
        assert!(max_u8_diff <= 1, "HLG LUT u8 drift too high: {max_u8_diff}");

        // Parallel in-place HLG transform must match serial hlg_to_sdr bit-for-bit.
        let mut buf: Vec<u8> = (0..5000u32)
            .flat_map(|i| {
                let r = ((i * 13) & 0xffff) as u16;
                let g = ((i * 29 + 1000) & 0xffff) as u16;
                let b = ((i * 53 + 2000) & 0xffff) as u16;
                [r, g, b].into_iter().flat_map(u16::to_ne_bytes)
            })
            .collect();
        let mut expected = buf.clone();
        transform_hlg_to_p3_in_place(&mut expected, 1);
        transform_hlg_to_p3_in_place(&mut buf, 4);
        assert_eq!(buf, expected);

        // Multi-block PNG encoding (>65535 bytes raw) must verify Adler-32 + CRC32 cleanly.
        let (pw, ph) = (320u32, 240u32);
        let gray: Vec<u8> = (0..(pw * ph) as usize).map(|i| (i.wrapping_mul(37) & 0xff) as u8).collect();
        let png = encode_gray8_png(pw, ph, &gray);
        assert_eq!(verify_gray8_png(&png, pw, ph), gray);
    }

    #[test]
    #[ignore = "full-resolution acceptance; run explicitly in release mode"]
    fn decodes_all_three_full_resolution_primaries() {
        for (name, expect_hlg) in [("hif420.HIF", false), ("hif422.HIF", false), ("hif422hlg.HIF", true)] {
            let bytes=std::fs::read(sample_path(name)).unwrap();
            let image=decode_bytes(&bytes).expect("primary full decode");
            assert_eq!((image.info.width,image.info.height),(9504,6336));
            assert_eq!(image.pixels.len(),9504*6336*6);
            assert!(image.pixels.iter().any(|&v|v != 0));
            if expect_hlg {
                assert!(
                    (GAINMAP_MIN_RATIO_THRESHOLD..=GAINMAP_MAX_RATIO_CAP).contains(&image.gainmap_max_ratio),
                    "unexpected dynamic max_ratio: {}",
                    image.gainmap_max_ratio
                );
                let gray = verify_gray8_png(&image.gainmap_png, 1188, 792);
                assert!(gray.iter().any(|&v| v == 0), "HLG gainmap should keep shadows/midtones at 0");
                assert!(gray.iter().any(|&v| v > 200), "HLG gainmap should normalize real highlights near 255");
            } else {
                assert!(image.gainmap_png.is_empty());
                assert_eq!(image.gainmap_max_ratio, 1.0);
            }
            assert!(decode_bytes(&bytes).is_err(),"retained image must reserve the sole decode slot");
        }
    }
}
