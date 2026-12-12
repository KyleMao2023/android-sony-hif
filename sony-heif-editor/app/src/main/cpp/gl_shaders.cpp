#include "gl_shaders.h"

namespace sony_editor {

namespace {

const char* kVertexShader = R"(#version 300 es
precision highp float;
layout(location = 0) in vec2 aPos;
out vec2 vScreenUv;
uniform int uFlipY;

void main() {
    gl_Position = vec4(aPos, 0.0, 1.0);
    if (uFlipY != 0) {
        vScreenUv = vec2(aPos.x * 0.5 + 0.5, aPos.y * 0.5 + 0.5);
    } else {
        vScreenUv = vec2(aPos.x * 0.5 + 0.5, 0.5 - aPos.y * 0.5);
    }
}
)";

const char* kFragmentShader = R"(#version 300 es
precision highp float;
precision highp sampler2D;
precision highp sampler3D;

in vec2 vScreenUv;
out vec4 fragColor;

uniform vec4 uCropRect; // left, top, right, bottom in post-rotate normalized [0..1]
uniform int uRotQuarter;
uniform float uStraightenRad;
uniform vec2 uFlip; // x: flipH (0 or 1), y: flipV (0 or 1)
uniform float uViewportAspect;
uniform float uSrcAspect;
uniform float uZoom;
uniform vec2 uPan;
uniform int uBypassCrop;
uniform int uIsTileExport;
uniform vec4 uTileUvRect; // x0, y0, x1, y1 in cropped output [0..1]

uniform sampler2D uProxyTex;
uniform sampler2D uRoiTex;
uniform int uHasRoi;
uniform vec4 uRoiUvRect; // x0, y0, w, h in source [0..1]
uniform sampler2D uCurveTex; // 256x1 RGBA16F: R, G, B, Master
uniform int uHasCurve;
uniform sampler3D uLutTex;
uniform int uHasLut;
uniform float uLutStrength;
uniform float uLutSize;
uniform sampler2D uToneMapTex; // 256x1 RGBA16F: log-HDR luminance -> perceptual SDR
uniform int uHasToneMapLut;

uniform float uExposure;
uniform float uBrightness;
uniform float uContrast;
uniform float uHighlights;
uniform float uShadows;
uniform float uWhites;
uniform float uBlacks;

uniform float uTemp;
uniform float uTint;
uniform float uVibrance;
uniform float uSaturation;
uniform float uHueShift;
uniform float uHslHue[8];
uniform float uHslSat[8];
uniform float uHslLum[8];

uniform int uToneMappingMode; // 0=BT2100_C1, 1=AGX, 2=FILMIC, 3=ACES_FILMIC, 4=CUSTOM
uniform float uShoulderKnee;
uniform float uHdrHeadroom;
uniform float uDisplayHdrRatio;
uniform int uOutputMode; // 0=HDR_SCRGB, 1=SDR_P3_PREVIEW, 2=EXPORT_SDR_P3, 3=EXPORT_SDR_SRGB, 4=GAINMAP, 5=HISTOGRAM, 6=SDR_SCRGB_LINEAR
uniform int uBypassEdits;
uniform int uIsHdrSource;
uniform float uGainmapMaxRatio;

const vec3 P3_LUMA = vec3(0.2289746, 0.6917385, 0.0792869);

vec3 p3ToSrgb(vec3 p3) {
    return vec3(
         1.2249401 * p3.r - 0.2249401 * p3.g,
        -0.0420569 * p3.r + 1.0420569 * p3.g,
        -0.0196376 * p3.r - 0.0786361 * p3.g + 1.0982737 * p3.b
    );
}

vec3 p3ToBt2020(vec3 p3) {
    return vec3(
         0.7538330 * p3.r + 0.1985974 * p3.g + 0.0475696 * p3.b,
         0.0457438 * p3.r + 0.9417772 * p3.g + 0.0124789 * p3.b,
        -0.0012103 * p3.r + 0.0176017 * p3.g + 0.9836086 * p3.b
    );
}

float hlgOetfScalar(float e) {
    float x = clamp(e, 0.0, 1.0);
    return (x <= 1.0 / 12.0) ? sqrt(3.0 * x) : (0.17883277 * log(12.0 * x - 0.28466892) + 0.55991073);
}

vec3 hlgOetf(vec3 c) {
    return vec3(hlgOetfScalar(c.r), hlgOetfScalar(c.g), hlgOetfScalar(c.b));
}

float srgbOetfScalar(float v) {
    float x = clamp(v, 0.0, 1.0);
    return (x <= 0.0031308) ? (12.92 * x) : (1.055 * pow(x, 1.0 / 2.4) - 0.055);
}

vec3 srgbOetf(vec3 c) {
    return vec3(srgbOetfScalar(c.r), srgbOetfScalar(c.g), srgbOetfScalar(c.b));
}

float srgbEotfScalar(float v) {
    float x = max(v, 0.0);
    return (x <= 0.04045) ? (x / 12.92) : pow((x + 0.055) / 1.055, 2.4);
}

vec3 srgbEotf(vec3 c) {
    return vec3(srgbEotfScalar(c.r), srgbEotfScalar(c.g), srgbEotfScalar(c.b));
}

// Converts rotated/flipped normalized UV into source image normalized UV.
vec2 rotFlipToSrcUv(vec2 ruv) {
    vec2 p = ruv;
    if (uFlip.x > 0.5) p.x = 1.0 - p.x;
    if (uFlip.y > 0.5) p.y = 1.0 - p.y;
    int q = ((uRotQuarter % 4) + 4) % 4;
    if (q == 1) return vec2(p.y, 1.0 - p.x);
    if (q == 2) return vec2(1.0 - p.x, 1.0 - p.y);
    if (q == 3) return vec2(1.0 - p.y, p.x);
    return p;
}

bool computeSourceUv(out vec2 srcUv) {
    float rotAspect = ((uRotQuarter & 1) != 0) ? (1.0 / max(uSrcAspect, 1e-4)) : uSrcAspect;
    vec4 crop = (uBypassCrop != 0) ? vec4(0.0, 0.0, 1.0, 1.0) : uCropRect;
    float cw = max(crop.z - crop.x, 1e-4);
    float ch = max(crop.w - crop.y, 1e-4);
    float outAspect = rotAspect * (cw / ch);

    vec2 q;
    if (uIsTileExport != 0) {
        q = mix(uTileUvRect.xy, uTileUvRect.zw, vScreenUv);
    } else {
        vec2 fitScale = (outAspect > uViewportAspect)
            ? vec2(1.0, uViewportAspect / max(outAspect, 1e-4))
            : vec2(outAspect / max(uViewportAspect, 1e-4), 1.0);
        q = (vScreenUv - 0.5 - uPan) / (fitScale * max(uZoom, 0.1)) + 0.5;
    }

    if (q.x < 0.0 || q.x > 1.0 || q.y < 0.0 || q.y > 1.0) {
        srcUv = vec2(0.0);
        return false;
    }

    vec2 rotUv = vec2(mix(crop.x, crop.z, q.x), mix(crop.y, crop.w, q.y));
    if (abs(uStraightenRad) > 1e-5) {
        vec2 center = vec2((crop.x + crop.z) * 0.5, (crop.y + crop.w) * 0.5);
        vec2 d = vec2((rotUv.x - center.x) * rotAspect, rotUv.y - center.y);
        float c = cos(uStraightenRad);
        float s = sin(uStraightenRad);
        vec2 dr = vec2(d.x * c + d.y * s, -d.x * s + d.y * c);
        rotUv = vec2(dr.x / rotAspect + center.x, dr.y + center.y);
    }

    if (rotUv.x < 0.0 || rotUv.x > 1.0 || rotUv.y < 0.0 || rotUv.y > 1.0) {
        srcUv = vec2(0.0);
        return false;
    }
    srcUv = rotFlipToSrcUv(rotUv);
    return true;
}

vec3 sampleSourceLinearP3(vec2 srcUv) {
    if (uHasRoi != 0) {
        vec2 local = (srcUv - uRoiUvRect.xy) / max(uRoiUvRect.zw, vec2(1e-6));
        if (local.x >= 0.001 && local.x <= 0.999 && local.y >= 0.001 && local.y <= 0.999) {
            return texture(uRoiTex, local).rgb;
        }
    }
    return texture(uProxyTex, clamp(srcUv, 0.0, 1.0)).rgb;
}

vec3 rgbToHsl(vec3 c) {
    float mx = max(c.r, max(c.g, c.b));
    float mn = min(c.r, min(c.g, c.b));
    float l = 0.5 * (mx + mn);
    float d = mx - mn;
    if (d <= 1e-6) {
        return vec3(0.0, 0.0, l);
    }
    float s = d / max(1e-6, 1.0 - abs(2.0 * l - 1.0));
    float h;
    if (mx == c.r) {
        h = (c.g - c.b) / d + (c.g < c.b ? 6.0 : 0.0);
    } else if (mx == c.g) {
        h = (c.b - c.r) / d + 2.0;
    } else {
        h = (c.r - c.g) / d + 4.0;
    }
    return vec3(h / 6.0, clamp(s, 0.0, 1.0), l);
}

float hue2rgb(float p, float q, float t) {
    float tt = fract(t);
    if (tt < 1.0 / 6.0) return p + (q - p) * 6.0 * tt;
    if (tt < 0.5) return q;
    if (tt < 2.0 / 3.0) return p + (q - p) * (2.0 / 3.0 - tt) * 6.0;
    return p;
}

vec3 hslToRgb(vec3 hsl) {
    float h = hsl.x;
    float s = clamp(hsl.y, 0.0, 1.5);
    float l = hsl.z;
    if (s <= 1e-6) return vec3(l);
    float q = (l < 0.5) ? (l * (1.0 + s)) : (l + s - l * s);
    float p = 2.0 * l - q;
    return vec3(
        hue2rgb(p, q, h + 1.0 / 3.0),
        hue2rgb(p, q, h),
        hue2rgb(p, q, h - 1.0 / 3.0)
    );
}

float bandWeight(float hDeg, float centerDeg, float widthDeg) {
    float diff = abs(hDeg - centerDeg);
    diff = min(diff, 360.0 - diff);
    float t = clamp(1.0 - diff / widthDeg, 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

vec3 applyColorAndHsl(vec3 c) {
    float y = dot(c, P3_LUMA);
    float hdrScale = max(1.0, max(c.r, max(c.g, c.b)));
    vec3 norm = max(c / hdrScale, vec3(0.0));
    vec3 hsl = rgbToHsl(norm);

    float hDeg = hsl.x * 360.0;
    float centers[8] = float[8](0.0, 30.0, 60.0, 120.0, 180.0, 240.0, 275.0, 320.0);
    float widths[8]  = float[8](32.0, 30.0, 42.0, 58.0, 52.0, 50.0, 42.0, 40.0);

    float dHue = uHueShift * 0.5;
    float dSat = 0.0;
    float dLum = 0.0;
    for (int i = 0; i < 8; ++i) {
        float w = bandWeight(hDeg, centers[i], widths[i]) * smoothstep(0.02, 0.15, hsl.y);
        dHue += w * uHslHue[i] * 0.15;
        dSat += w * uHslSat[i];
        dLum += w * uHslLum[i];
    }

    float vibBoost = uVibrance * (1.0 - hsl.y) * 0.75;
    hsl.x = fract(hsl.x + dHue);
    hsl.y = clamp(hsl.y * (1.0 + uSaturation + vibBoost + dSat), 0.0, 1.4);
    vec3 outNorm = hslToRgb(hsl);
    vec3 res = outNorm * hdrScale;
    float lumGain = clamp(1.0 + dLum * 0.45, 0.35, 1.85);
    res *= lumGain;
    // Gently keep neutral grays unchanged when global saturation = -1
    float newY = dot(res, P3_LUMA);
    if (uSaturation < -0.999 && abs(uVibrance) < 0.001) {
        return vec3(y);
    }
    if (abs(dLum) < 1e-4 && abs(uSaturation) < 1e-4 && abs(uVibrance) < 1e-4) {
        float scale = (newY > 1e-6) ? (y / newY) : 1.0;
        res *= mix(1.0, scale, 0.25);
    }
    return res;
}

float evalChannelCurve(float linVal, int chIdx) {
    float neg = min(linVal, 0.0);
    float pos = max(linVal, 0.0);
    float head = max(pos - 1.0, 0.0);
    float base = min(pos, 1.0);
    float p = srgbOetfScalar(base);

    // Sample RGB channel curve (R=0, G=1, B=2)
    vec4 c0 = texture(uCurveTex, vec2(clamp(p, 0.0, 1.0), 0.5));
    float chOut = (chIdx == 0) ? c0.r : ((chIdx == 1) ? c0.g : c0.b);
    // Apply Master curve (alpha channel)
    vec4 cM = texture(uCurveTex, vec2(clamp(chOut, 0.0, 1.0), 0.5));
    float pOut = cM.a;

    float linOut = srgbEotfScalar(pOut);
    if (head > 0.0) {
        vec4 top0 = texture(uCurveTex, vec2(0.95, 0.5));
        float tCh0 = (chIdx == 0) ? top0.r : ((chIdx == 1) ? top0.g : top0.b);
        float topM0 = texture(uCurveTex, vec2(clamp(tCh0, 0.0, 1.0), 0.5)).a;
        vec4 top1 = texture(uCurveTex, vec2(1.0, 0.5));
        float tCh1 = (chIdx == 0) ? top1.r : ((chIdx == 1) ? top1.g : top1.b);
        float topM1 = texture(uCurveTex, vec2(clamp(tCh1, 0.0, 1.0), 0.5)).a;
        float slope = clamp((srgbEotfScalar(topM1) - srgbEotfScalar(topM0)) / max(1.0 - srgbEotfScalar(0.95), 1e-4), 0.2, 2.0);
        linOut += head * slope;
    }
    return linOut + neg;
}

vec3 applyEditParams(vec3 p3) {
    vec3 c = p3;

    // 1. Exposure + Temperature/Tint in linear Display P3
    c *= exp2(uExposure);
    vec3 wbGain = vec3(
        1.0 + 0.22 * uTemp + 0.06 * uTint,
        1.0 - 0.14 * uTint,
        1.0 - 0.22 * uTemp + 0.06 * uTint
    );
    wbGain = max(wbGain, vec3(0.2));
    wbGain /= max(dot(wbGain, P3_LUMA), 1e-4);
    c *= wbGain;

    // 2. Tone sliders in luminance domain
    float y = max(dot(c, P3_LUMA), 0.0);
    if (y > 1e-6) {
        float yNew = y;

        // Blacks (toe lift/crush around 0..0.15)
        if (abs(uBlacks) > 1e-4) {
            float toeW = 1.0 - smoothstep(0.0, 0.18, yNew);
            yNew = max(0.0, yNew + uBlacks * 0.045 * toeW);
        }

        // Whites (scales upper range)
        if (abs(uWhites) > 1e-4) {
            float whiteW = smoothstep(0.18, 1.0, yNew);
            yNew *= mix(1.0, exp2(uWhites * 0.65), whiteW);
        }

        // Shadows
        if (abs(uShadows) > 1e-4) {
            float shW = pow(1.0 - smoothstep(0.0, 0.45, yNew), 1.4);
            yNew *= exp2(uShadows * 1.35 * shW);
        }

        // Highlights (can pull down >1.0 HLG highlights smoothly)
        if (abs(uHighlights) > 1e-4) {
            float hiW = smoothstep(0.22, 1.35, yNew);
            yNew *= exp2(uHighlights * 1.25 * hiW);
        }

        // Brightness (perceptual midtone shift)
        if (abs(uBrightness) > 1e-4) {
            float bExp = exp2(-uBrightness * 0.55);
            if (yNew <= 1.0) {
                yNew = pow(max(yNew, 0.0), bExp);
            } else {
                yNew = 1.0 + (yNew - 1.0) * exp2(uBrightness * 0.35);
            }
        }

        // Contrast around 0.18 middle gray
        if (abs(uContrast) > 1e-4) {
            float k = 1.0 + uContrast * 0.65;
            if (yNew <= 1.2) {
                yNew = 0.18 * pow(max(yNew / 0.18, 1e-5), k);
            } else {
                float at12 = 0.18 * pow(1.2 / 0.18, k);
                yNew = at12 + (yNew - 1.2) * mix(1.0, k, 0.45);
            }
        }

        c *= (max(yNew, 0.0) / y);
    }

    // 3. Vibrance, Saturation, Global Hue, 8-band HSL
    c = applyColorAndHsl(c);

    // 4. Tone Curve (per-channel + Master with HDR headroom continuation)
    if (uHasCurve != 0) {
        c = vec3(
            evalChannelCurve(c.r, 0),
            evalChannelCurve(c.g, 1),
            evalChannelCurve(c.b, 2)
        );
    }
    return c;
}

// Exact port of sony-heif-module 0.3.1 BT.2100 C1 luminance-driven shoulder + constant-hue gamut map
vec3 toneMapBt2100(vec3 hdr, float knee) {
    float y = max(dot(hdr, P3_LUMA), 0.0);
    if (y <= 1e-7) return vec3(0.0);
    float k = clamp(knee, 0.10, 0.85);
    float head = 1.0 - k;
    float yOut = (y <= k) ? y : (k + head * (y - k) / ((y - k) + head));
    vec3 c = hdr * (yOut / y);

    float a = clamp(yOut * 0.70, 0.0, 1.0);
    float frac = 1.0;
    float maxC = max(c.r, max(c.g, c.b));
    if (maxC > 1.0 && maxC > a) {
        frac = min(frac, (1.0 - a) / (maxC - a));
    }
    float minC = min(c.r, min(c.g, c.b));
    if (minC < 0.0 && a > minC) {
        frac = min(frac, a / (a - minC));
    }
    frac = clamp(frac, 0.0, 1.0);
    return clamp(a + frac * (c - a), 0.0, 1.0);
}

// AgX-inspired inset -> sigmoid -> outset tone curve
vec3 toneMapAgx(vec3 hdr) {
    const mat3 agxInset = mat3(
        0.84247906, 0.04232824, 0.04237565,
        0.07843360, 0.87846864, 0.07843360,
        0.07922375, 0.07916613, 0.87914297
    );
    const mat3 agxOutset = mat3(
         1.19687900, -0.05289685, -0.05297163,
        -0.09802088,  1.15190313, -0.09804345,
        -0.09902974, -0.09896118,  1.15107367
    );
    vec3 v = max(agxInset * max(hdr, vec3(0.0)), vec3(1e-6));
    vec3 x = clamp((log2(v) + 10.0) / 14.5, 0.0, 1.0);
    vec3 x2 = x * x;
    vec3 x4 = x2 * x2;
    vec3 y = 15.5 * x4 * x2 - 40.14 * x4 * x + 31.96 * x4 - 6.868 * x2 * x + 0.4298 * x2 + 0.1191 * x - 0.00232;
    vec3 outSrgb = clamp(agxOutset * y, 0.0, 1.0);
    return srgbEotf(outSrgb);
}

// Filmic ACES-like curve in Display P3
vec3 toneMapFilmic(vec3 hdr) {
    vec3 x = max(hdr, vec3(0.0));
    float y = dot(x, P3_LUMA);
    if (y <= 1e-7) return vec3(0.0);
    float yOut = clamp((y * (2.51 * y + 0.03)) / (y * (2.43 * y + 0.59) + 0.14), 0.0, 1.0);
    vec3 c = x * (yOut / y);
    float a = clamp(yOut * 0.72, 0.0, 1.0);
    float maxC = max(c.r, max(c.g, c.b));
    float frac = (maxC > 1.0 && maxC > a) ? clamp((1.0 - a) / (maxC - a), 0.0, 1.0) : 1.0;
    return clamp(a + frac * (c - a), 0.0, 1.0);
}

// Authentic Stephen Hill ACES Filmic RRT+ODT in AP1 (via exact Display P3 D65 <-> AP1 D60)
vec3 toneMapAcesFilmic(vec3 p3Hdr) {
    const mat3 p3ToAp1 = mat3(
        0.715662, 0.054585, 0.012708,
        0.231368, 0.928216, 0.067191,
        0.052970, 0.017199, 0.920101
    );
    const mat3 ap1ToP3 = mat3(
         1.301723, -0.045424, 0.017046,
        -0.240058,  1.053718, 0.004905,
        -0.061665, -0.008294, 0.978042
    );
    vec3 v = max(p3ToAp1 * max(p3Hdr, vec3(0.0)), vec3(0.0));
    vec3 a = v * (v + 0.0245786) - 0.000090537;
    vec3 b = v * (0.983729 * v + 0.4329510) + 0.238081;
    vec3 o = clamp(a / max(b, vec3(1e-5)), 0.0, 1.0);
    return clamp(ap1ToP3 * o, 0.0, 1.0);
}

// User-editable log-HDR luminance curve [0..6.0] -> perceptual SDR + constant-hue gamut projection
vec3 toneMapCustom(vec3 hdr) {
    float y = max(dot(hdr, P3_LUMA), 0.0);
    if (y <= 1e-7) return vec3(0.0);
    float x = clamp(log2(1.0 + 8.0 * y) / log2(49.0), 0.0, 1.0);
    float pOut = (uHasToneMapLut != 0) ? texture(uToneMapTex, vec2(x, 0.5)).r : srgbOetfScalar(min(y, 1.0));
    float yOut = srgbEotfScalar(pOut);
    vec3 c = hdr * (yOut / y);

    float a = clamp(yOut * 0.70, 0.0, 1.0);
    float frac = 1.0;
    float maxC = max(c.r, max(c.g, c.b));
    if (maxC > 1.0 && maxC > a) {
        frac = min(frac, (1.0 - a) / (maxC - a));
    }
    float minC = min(c.r, min(c.g, c.b));
    if (minC < 0.0 && a > minC) {
        frac = min(frac, a / (a - minC));
    }
    frac = clamp(frac, 0.0, 1.0);
    return clamp(a + frac * (c - a), 0.0, 1.0);
}

vec3 sdrGamutClip(vec3 c) {
    float minC = min(c.r, min(c.g, c.b));
    float maxC = max(c.r, max(c.g, c.b));
    if (minC >= 0.0 && maxC <= 1.0) {
        return c;
    }
    float y = max(dot(c, P3_LUMA), 0.0);
    if (y <= 1e-7) return vec3(0.0);
    float a = clamp(min(y, 1.0) * 0.70, 0.0, 1.0);
    float frac = 1.0;
    if (maxC > 1.0 && maxC > a) {
        frac = min(frac, (1.0 - a) / (maxC - a));
    }
    if (minC < 0.0 && a > minC) {
        frac = min(frac, a / (a - minC));
    }
    frac = clamp(frac, 0.0, 1.0);
    return clamp(a + frac * (c - a), 0.0, 1.0);
}

vec3 toneMapToSdrP3(vec3 hdr) {
    if (uToneMappingMode == 1) return toneMapAgx(hdr);
    if (uToneMappingMode == 2) return toneMapFilmic(hdr);
    if (uToneMappingMode == 3) return toneMapAcesFilmic(hdr);
    if (uToneMappingMode == 4) return toneMapCustom(hdr);
    if (uIsHdrSource == 0) return sdrGamutClip(hdr);
    return toneMapBt2100(hdr, uShoulderKnee);
}

vec3 apply3dLutOnSdr(vec3 sdrLin) {
    if (uHasLut == 0 || uLutStrength <= 1e-4) return sdrLin;
    vec3 sdrOetf = srgbOetf(sdrLin);
    float n = max(uLutSize, 2.0);
    vec3 coord = sdrOetf * ((n - 1.0) / n) + (0.5 / n);
    vec3 lutOut = texture(uLutTex, coord).rgb;
    vec3 blendedOetf = mix(sdrOetf, lutOut, clamp(uLutStrength, 0.0, 1.0));
    return srgbEotf(blendedOetf);
}

// Compresses HDR luminance gently above target display/export headroom while preserving SDR region
vec3 compressHdrToHeadroom(vec3 hdr, float maxRatio) {
    float target = max(maxRatio, 1.01);
    float y = max(dot(hdr, P3_LUMA), 0.0);
    if (y <= 1e-7) return vec3(0.0);
    float knee = min(0.85 * target, max(0.85, target * 0.65));
    float yOut = y;
    if (y > knee) {
        float head = max(target - knee, 0.05);
        float d = y - knee;
        yOut = knee + head * d / (d + head);
    }
    vec3 c = hdr * (yOut / y);
    float minC = min(c.r, min(c.g, c.b));
    if (minC < 0.0) {
        float a = max(yOut, 0.0);
        float frac = (a > minC) ? clamp(a / (a - minC), 0.0, 1.0) : 0.0;
        c = a + frac * (c - a);
    }
    return c;
}

void main() {
    vec2 srcUv;
    if (!computeSourceUv(srcUv)) {
        fragColor = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }

    vec3 linP3 = sampleSourceLinearP3(srcUv);
    if (uBypassEdits == 0) {
        linP3 = applyEditParams(linP3);
    }

    vec3 sdrP3 = toneMapToSdrP3(linP3);
    if (uHasLut != 0 && uLutStrength > 1e-4 && uBypassEdits == 0) {
        vec3 sdrBefore = sdrP3;
        sdrP3 = apply3dLutOnSdr(sdrP3);
        vec3 gradeRatio = sdrP3 / max(sdrBefore, vec3(1e-3));
        vec3 weight = smoothstep(vec3(0.0), vec3(0.04), sdrBefore);
        linP3 = max(linP3, vec3(0.0)) * mix(vec3(1.0), clamp(gradeRatio, 0.25, 2.5), weight);
    }

    if (uOutputMode == 0) {
        // Real-time HDR Preview in EGL scRGB linear (BT.709 primaries, extended >1.0 range)
        float hdrBlend = smoothstep(1.02, 1.25, uDisplayHdrRatio);
        vec3 hdrP3 = compressHdrToHeadroom(linP3, max(uDisplayHdrRatio, 1.05));
        vec3 outP3 = mix(sdrP3, hdrP3, hdrBlend);
        fragColor = vec4(p3ToSrgb(outP3), 1.0);
    } else if (uOutputMode == 7) {
        // Native 10-bit ITU-R BT.2100 HLG surface output
        vec3 lin2020 = max(p3ToBt2020(linP3), vec3(0.0));
        float yDisp = dot(lin2020, vec3(0.2627, 0.6780, 0.0593));
        if (yDisp > 3.8) {
            float head = 5.172924 - 3.8;
            float d = yDisp - 3.8;
            float yOut = 3.8 + head * d / (d + head);
            lin2020 *= (yOut / yDisp);
            yDisp = yOut;
        }
        float yNorm = clamp(yDisp / 5.172924, 0.0, 1.0);
        float yScene = pow(yNorm, 1.0 / 1.15);
        vec3 scene2020 = (yDisp > 1e-6) ? clamp(lin2020 * (yScene / yDisp), 0.0, 1.0) : vec3(0.0);
        fragColor = vec4(hlgOetf(scene2020), 1.0);
    } else if (uOutputMode == 6) {
        // SDR Display P3 content on a linear scRGB EGLSurface (must stay linear, no srgbOetf)
        fragColor = vec4(p3ToSrgb(sdrP3), 1.0);
    } else if (uOutputMode == 1 || uOutputMode == 2) {
        // SDR Display P3 gamma preview or Display P3 JPEG export
        fragColor = vec4(srgbOetf(sdrP3), 1.0);
    } else if (uOutputMode == 3) {
        // SDR sRGB gamma preview or sRGB JPEG export
        vec3 srgbLin = clamp(p3ToSrgb(sdrP3), 0.0, 1.0);
        fragColor = vec4(srgbOetf(srgbLin), 1.0);
    } else if (uOutputMode == 4) {
        // Ultra HDR Gainmap pass (normalized log2(Y_hdr / Y_sdr) / log2(maxRatio))
        vec3 hdrCap = compressHdrToHeadroom(linP3, uHdrHeadroom);
        float yHdr = max(dot(hdrCap, P3_LUMA), 0.0);
        float ySdr = max(dot(sdrP3, P3_LUMA), 1e-5);
        float ratio = clamp(yHdr / ySdr, 1.0, max(uGainmapMaxRatio, 1.01));
        float encoded = 0.0;
        if (uGainmapMaxRatio > 1.001 && ratio > 1.0) {
            encoded = clamp(log2(ratio) / log2(uGainmapMaxRatio), 0.0, 1.0);
        }
        fragColor = vec4(encoded, encoded, encoded, 1.0);
    } else {
        // Histogram pass: RGB = sRGB SDR, A = HDR luminance headroom [0..4] / 4.0
        vec3 hdrCap = compressHdrToHeadroom(linP3, max(uHdrHeadroom, 1.0));
        float yHdr = max(dot(hdrCap, P3_LUMA), 0.0);
        float hdrPacked = clamp(yHdr / 4.0, 0.0, 1.0);
        fragColor = vec4(srgbOetf(sdrP3), hdrPacked);
    }
}
)";

GLuint compileShader(GLenum type, const char* src, std::string& errorOut) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char buf[1024] = {};
        glGetShaderInfoLog(s, sizeof(buf), nullptr, buf);
        errorOut = buf;
        glDeleteShader(s);
        return 0;
    }
    return s;
}

} // namespace

bool ShaderProgram::create(std::string& errorOut) {
    destroy();
    GLuint vs = compileShader(GL_VERTEX_SHADER, kVertexShader, errorOut);
    if (!vs) {
        errorOut = "VS: " + errorOut;
        return false;
    }
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, kFragmentShader, errorOut);
    if (!fs) {
        glDeleteShader(vs);
        errorOut = "FS: " + errorOut;
        return false;
    }

    program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
        char buf[1024] = {};
        glGetProgramInfoLog(program, sizeof(buf), nullptr, buf);
        errorOut = std::string("Link: ") + buf;
        destroy();
        return false;
    }

    auto loc = [&](const char* name) { return glGetUniformLocation(program, name); };
    uCropRect = loc("uCropRect");
    uRotQuarter = loc("uRotQuarter");
    uStraightenRad = loc("uStraightenRad");
    uFlip = loc("uFlip");
    uViewportAspect = loc("uViewportAspect");
    uSrcAspect = loc("uSrcAspect");
    uZoom = loc("uZoom");
    uPan = loc("uPan");
    uBypassCrop = loc("uBypassCrop");
    uIsTileExport = loc("uIsTileExport");
    uTileUvRect = loc("uTileUvRect");
    uFlipY = loc("uFlipY");

    uProxyTex = loc("uProxyTex");
    uRoiTex = loc("uRoiTex");
    uHasRoi = loc("uHasRoi");
    uRoiUvRect = loc("uRoiUvRect");
    uCurveTex = loc("uCurveTex");
    uHasCurve = loc("uHasCurve");
    uLutTex = loc("uLutTex");
    uHasLut = loc("uHasLut");
    uLutStrength = loc("uLutStrength");
    uLutSize = loc("uLutSize");
    uToneMapTex = loc("uToneMapTex");
    uHasToneMapLut = loc("uHasToneMapLut");

    uExposure = loc("uExposure");
    uBrightness = loc("uBrightness");
    uContrast = loc("uContrast");
    uHighlights = loc("uHighlights");
    uShadows = loc("uShadows");
    uWhites = loc("uWhites");
    uBlacks = loc("uBlacks");

    uTemp = loc("uTemp");
    uTint = loc("uTint");
    uVibrance = loc("uVibrance");
    uSaturation = loc("uSaturation");
    uHueShift = loc("uHueShift");
    uHslHue = loc("uHslHue");
    uHslSat = loc("uHslSat");
    uHslLum = loc("uHslLum");

    uToneMappingMode = loc("uToneMappingMode");
    uShoulderKnee = loc("uShoulderKnee");
    uHdrHeadroom = loc("uHdrHeadroom");
    uDisplayHdrRatio = loc("uDisplayHdrRatio");
    uOutputMode = loc("uOutputMode");
    uBypassEdits = loc("uBypassEdits");
    uIsHdrSource = loc("uIsHdrSource");
    uGainmapMaxRatio = loc("uGainmapMaxRatio");

    return true;
}

void ShaderProgram::destroy() {
    if (program != 0) {
        glDeleteProgram(program);
        program = 0;
    }
}

} // namespace sony_editor
