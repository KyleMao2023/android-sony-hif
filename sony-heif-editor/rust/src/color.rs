use std::sync::OnceLock;

pub const PRIMARIES_BT709: u32 = 1;
pub const PRIMARIES_BT2020: u32 = 9;
pub const PRIMARIES_DISPLAY_P3: u32 = 12;

pub const TRANSFER_BT709: u32 = 1;
pub const TRANSFER_UNSPECIFIED: u32 = 2;
pub const TRANSFER_SRGB: u32 = 13;
pub const TRANSFER_HLG: u32 = 18;

// ITU-R BT.2100 / BT.2408 HLG viewing parameters matching sony-heif-module 0.3.1:
// diffuse white (HLG 0.75, E=0.26496256) maps to 1.12 linear; gamma=1.15.
const HLG_OOTF_GAMMA: f32 = 1.15;
const HLG_WHITE_TARGET: f32 = 1.12;
const HLG_DIFFUSE_WHITE_LINEAR: f32 = 0.26496256;
const HLG_SHOULDER_KNEE: f32 = 0.35;
const HLG_SHOULDER_HEAD: f32 = 1.0 - HLG_SHOULDER_KNEE;
const HLG_GAMUT_ANCHOR: f32 = 0.70;

const P3_YR: f32 = 0.2289746;
const P3_YG: f32 = 0.6917385;
const P3_YB: f32 = 0.0792869;

const OOTF_N: usize = 16384;

pub const F16_ONE: u16 = 0x3C00;

pub struct ColorTables {
    pub hlg_inverse: Vec<f32>,
    pub ootf_gain: Vec<f32>,
    pub srgb_eotf: Vec<f32>,
    pub srgb_oetf: Vec<u16>,
}

static COLOR_TABLES: OnceLock<Box<ColorTables>> = OnceLock::new();

pub fn color_tables() -> &'static ColorTables {
    COLOR_TABLES.get_or_init(|| {
        let mut hlg_inverse = Vec::with_capacity(65536);
        let mut srgb_eotf = Vec::with_capacity(65536);
        let mut srgb_oetf = Vec::with_capacity(65536);
        for i in 0..=65535 {
            let v = i as f32 / 65535.0;
            hlg_inverse.push(if v <= 0.5 {
                v * v / 3.0
            } else {
                (((v - 0.55991073) / 0.17883277).exp() + 0.28466892) / 12.0
            });
            srgb_eotf.push(if v <= 0.04045 {
                v / 12.92
            } else {
                ((v + 0.055) / 1.055).powf(2.4)
            });
            let o = if v <= 0.0031308 {
                12.92 * v
            } else {
                1.055 * v.powf(1.0 / 2.4) - 0.055
            };
            srgb_oetf.push((o.clamp(0.0, 1.0) * 65535.0 + 0.5) as u16);
        }
        let hdr_scale = HLG_WHITE_TARGET / HLG_DIFFUSE_WHITE_LINEAR.powf(HLG_OOTF_GAMMA);
        let gamma_m1 = HLG_OOTF_GAMMA - 1.0;
        let mut ootf_gain = Vec::with_capacity(OOTF_N);
        for i in 0..OOTF_N {
            let s = i as f32 / (OOTF_N - 1) as f32;
            let y = s * s;
            ootf_gain.push(if y > 0.0 {
                y.powf(gamma_m1) * hdr_scale
            } else {
                0.0
            });
        }
        Box::new(ColorTables {
            hlg_inverse,
            ootf_gain,
            srgb_eotf,
            srgb_oetf,
        })
    })
}

/// BT.2020 Linear (D65) -> Display P3 Linear (D65).
#[inline(always)]
pub fn bt2020_to_p3(r: f32, g: f32, b: f32) -> [f32; 3] {
    [
        1.343578 * r - 0.282180 * g - 0.061399 * b,
        -0.065297 * r + 1.075788 * g - 0.010490 * b,
        0.002822 * r - 0.019598 * g + 1.016777 * b,
    ]
}

/// sRGB / BT.709 Linear (D65) -> Display P3 Linear (D65).
#[inline(always)]
pub fn srgb_to_p3(r: f32, g: f32, b: f32) -> [f32; 3] {
    [
        0.8224620 * r + 0.1775380 * g,
        0.0331942 * r + 0.9668058 * g,
        0.0170826 * r + 0.0723974 * g + 0.9105200 * b,
    ]
}

/// Converts a single RGB16 pixel (from heic-rs `PixelLayout::Rgb16`) into
/// scene/display Linear Display P3 floats without truncating HDR headroom.
#[inline(always)]
pub fn rgb16_pixel_to_linear_p3(
    t: &ColorTables,
    rgb: [u16; 3],
    primaries: u32,
    transfer: u32,
) -> [f32; 3] {
    if transfer == TRANSFER_HLG {
        let r = t.hlg_inverse[rgb[0] as usize];
        let g = t.hlg_inverse[rgb[1] as usize];
        let b = t.hlg_inverse[rgb[2] as usize];
        let y = if primaries == PRIMARIES_BT2020 {
            (0.2627 * r + 0.6780 * g + 0.0593 * b).clamp(0.0, 1.0)
        } else if primaries == PRIMARIES_DISPLAY_P3 {
            (P3_YR * r + P3_YG * g + P3_YB * b).clamp(0.0, 1.0)
        } else {
            (0.2126 * r + 0.7152 * g + 0.0722 * b).clamp(0.0, 1.0)
        };
        let ootf_idx = ((y.sqrt() * (OOTF_N - 1) as f32 + 0.5) as usize).min(OOTF_N - 1);
        let ootf = t.ootf_gain[ootf_idx];
        let p3 = match primaries {
            PRIMARIES_BT2020 => bt2020_to_p3(r, g, b),
            PRIMARIES_DISPLAY_P3 => [r, g, b],
            _ => srgb_to_p3(r, g, b),
        };
        [p3[0] * ootf, p3[1] * ootf, p3[2] * ootf]
    } else {
        let r = t.srgb_eotf[rgb[0] as usize];
        let g = t.srgb_eotf[rgb[1] as usize];
        let b = t.srgb_eotf[rgb[2] as usize];
        match primaries {
            PRIMARIES_BT2020 => bt2020_to_p3(r, g, b),
            PRIMARIES_DISPLAY_P3 => [r, g, b],
            _ => srgb_to_p3(r, g, b),
        }
    }
}

/// Reference BT.2100 C1 luminance-driven shoulder + constant-hue gamut projection
/// used for instant embedded thumbnail SDR rendering and parity verification.
#[inline(always)]
pub fn p3_hdr_to_sdr_luma_gamut(hdr: [f32; 3]) -> [f32; 3] {
    let y = (P3_YR * hdr[0] + P3_YG * hdr[1] + P3_YB * hdr[2]).max(0.0);
    if y <= 1e-7 {
        return [0.0, 0.0, 0.0];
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
    [
        (a + frac * (c[0] - a)).clamp(0.0, 1.0),
        (a + frac * (c[1] - a)).clamp(0.0, 1.0),
        (a + frac * (c[2] - a)).clamp(0.0, 1.0),
    ]
}

#[inline(always)]
pub fn srgb_oetf_u8(t: &ColorTables, v: f32) -> u8 {
    let idx = ((v.clamp(0.0, 1.0) * 65535.0 + 0.5) as usize).min(65535);
    ((u32::from(t.srgb_oetf[idx]) * 255 + 32768) / 65535) as u8
}

/// Converts IEEE-754 `f32` to `f16` bits (`u16`), clamping finite values to
/// `[-65504.0, 65504.0]` and sanitizing `NaN` to `0.0` so GPU `RGBA16F` textures
/// never receive Inf/NaN.
#[inline(always)]
pub fn f32_to_f16(x: f32) -> u16 {
    if x.is_nan() {
        return 0;
    }
    let clamped = x.clamp(-65504.0, 65504.0);
    let bits = clamped.to_bits();
    let sign = ((bits >> 16) & 0x8000) as u16;
    let abs_bits = bits & 0x7FFF_FFFF;

    if abs_bits < 0x3880_0000 {
        // Subnormal or zero in f16 (exponent < -14)
        if abs_bits < 0x3300_0000 {
            return sign; // Underflows to signed zero
        }
        let exp = (abs_bits >> 23) as i32;
        let mant = (abs_bits & 0x007F_FFFF) | 0x0080_0000;
        let shift = 126 - exp; // 14 + (112 - exp) = 126 - exp (in 1..=25)
        let half_mant = (mant >> shift) as u16;
        // Round to nearest even
        let round_bit = 1u32 << (shift - 1);
        let sticky = mant & (round_bit - 1);
        let lsb = (mant >> shift) & 1;
        let round_up = (mant & round_bit) != 0 && (sticky != 0 || lsb != 0);
        return sign | (half_mant + u16::from(round_up));
    }

    let exp = ((abs_bits >> 23) as i32) - 112;
    if exp >= 31 {
        return sign | 0x7BFF; // Max finite half
    }
    let mant = abs_bits & 0x007F_FFFF;
    let half_mant = (mant >> 13) as u16;
    let round_bit = 0x1000u32;
    let sticky = mant & 0x0FFF;
    let lsb = (mant >> 13) & 1;
    let round_up = (mant & round_bit) != 0 && (sticky != 0 || lsb != 0);
    let mag = ((exp as u16) << 10) + half_mant + u16::from(round_up);
    if (mag & 0x7C00) == 0x7C00 {
        return sign | 0x7BFF;
    }
    sign | mag
}

/// Converts IEEE-754 `f16` bits (`u16`) back to `f32` (for verification & tests).
pub fn f16_to_f32(h: u16) -> f32 {
    let sign = u32::from(h & 0x8000) << 16;
    let exp = u32::from((h >> 10) & 0x1F);
    let mant = u32::from(h & 0x03FF);
    let bits = if exp == 0 {
        if mant == 0 {
            sign
        } else {
            let mut m = mant;
            let mut e = 113u32;
            while (m & 0x0400) == 0 {
                m <<= 1;
                e -= 1;
            }
            m &= 0x03FF;
            sign | (e << 23) | (m << 13)
        }
    } else if exp == 31 {
        sign | 0x7F80_0000 | (mant << 13)
    } else {
        sign | ((exp + 112) << 23) | (mant << 13)
    };
    f32::from_bits(bits)
}
