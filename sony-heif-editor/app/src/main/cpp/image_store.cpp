#include "image_store.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace sony_editor {

namespace {

constexpr uint16_t kF16One = 0x3C00;

inline float srgbEotf(uint8_t u) {
    float v = static_cast<float>(u) / 255.0f;
    if (v <= 0.04045f) {
        return v / 12.92f;
    }
    return std::pow((v + 0.055f) / 1.055f, 2.4f);
}

inline void srgbToP3(float r, float g, float b, float out[3]) {
    out[0] = 0.8224620f * r + 0.1775380f * g;
    out[1] = 0.0331942f * r + 0.9668058f * g;
    out[2] = 0.0170826f * r + 0.0723974f * g + 0.9105200f * b;
}

inline void bt2020ToP3(float r, float g, float b, float out[3]) {
    out[0] = 1.343578f * r - 0.282180f * g - 0.061399f * b;
    out[1] = -0.065297f * r + 1.075788f * g - 0.010490f * b;
    out[2] = 0.002822f * r - 0.019598f * g + 1.016777f * b;
}

void computeProxyDims(uint32_t sw, uint32_t sh, uint32_t maxEdge, uint32_t& dw, uint32_t& dh) {
    if (std::max(sw, sh) <= maxEdge) {
        dw = sw;
        dh = sh;
    } else if (sw >= sh) {
        dw = maxEdge;
        dh = static_cast<uint32_t>(std::max<uint64_t>(
            1, (static_cast<uint64_t>(sh) * maxEdge + sw / 2) / sw));
    } else {
        dh = maxEdge;
        dw = static_cast<uint32_t>(std::max<uint64_t>(
            1, (static_cast<uint64_t>(sw) * maxEdge + sh / 2) / sh));
    }
}

} // namespace

uint16_t floatToHalf(float x) {
    if (std::isnan(x)) {
        return 0;
    }
    float clamped = std::max(-65504.0f, std::min(65504.0f, x));
    uint32_t bits = 0;
    std::memcpy(&bits, &clamped, sizeof(bits));
    uint16_t sign = static_cast<uint16_t>((bits >> 16) & 0x8000u);
    uint32_t absBits = bits & 0x7FFFFFFFu;

    if (absBits < 0x38800000u) {
        if (absBits < 0x33000000u) {
            return sign;
        }
        int32_t exp = static_cast<int32_t>(absBits >> 23);
        uint32_t mant = (absBits & 0x007FFFFFu) | 0x00800000u;
        int32_t shift = 126 - exp;
        uint16_t halfMant = static_cast<uint16_t>(mant >> shift);
        uint32_t roundBit = 1u << (shift - 1);
        uint32_t sticky = mant & (roundBit - 1);
        uint32_t lsb = (mant >> shift) & 1u;
        bool roundUp = (mant & roundBit) != 0 && (sticky != 0 || lsb != 0);
        return static_cast<uint16_t>(sign | (halfMant + (roundUp ? 1u : 0u)));
    }

    int32_t exp = static_cast<int32_t>(absBits >> 23) - 112;
    if (exp >= 31) {
        return static_cast<uint16_t>(sign | 0x7BFFu);
    }
    uint32_t mant = absBits & 0x007FFFFFu;
    uint16_t halfMant = static_cast<uint16_t>(mant >> 13);
    uint32_t sticky = mant & 0x0FFFu;
    uint32_t lsb = (mant >> 13) & 1u;
    bool roundUp = (mant & 0x1000u) != 0 && (sticky != 0 || lsb != 0);
    uint16_t mag = static_cast<uint16_t>((static_cast<uint32_t>(exp) << 10) + halfMant + (roundUp ? 1u : 0u));
    if ((mag & 0x7C00u) == 0x7C00u) {
        return static_cast<uint16_t>(sign | 0x7BFFu);
    }
    return static_cast<uint16_t>(sign | mag);
}

ImageStore::~ImageStore() {
    clear();
}

void ImageStore::clearLocked() {
    if (rustHandle_ != nullptr) {
        editor_hif_free(rustHandle_);
        rustHandle_ = nullptr;
    }
    exifTiff_.clear();
    exifTiff_.shrink_to_fit();
    bitmapRgba8_.clear();
    bitmapRgba8_.shrink_to_fit();
    gainmap_ = GainmapParams{};
    proxyRgba16f_.clear();
    proxyRgba16f_.shrink_to_fit();
    meta_ = ActiveImageMetadata{};
    kind_ = Kind::None;
}

void ImageStore::clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    clearLocked();
}

bool ImageStore::loadHif(const uint8_t* data, size_t len, std::string& errorOut) {
    if (data == nullptr || len == 0) {
        errorOut = "empty HIF buffer";
        return false;
    }
    // Decode outside mutex first, or hold lock cleanly after releasing old image
    // so peak RAM stays minimal (never hold two 60MP RGB16 buffers simultaneously).
    {
        std::lock_guard<std::mutex> lock(mutex_);
        clearLocked();
    }

    void* handle = editor_hif_decode_raw(data, len);
    if (handle == nullptr) {
        const char* err = editor_hif_last_error();
        errorOut = err ? err : "failed to decode HIF";
        return false;
    }

    EditorHifInfo info{};
    if (!editor_hif_get_info(handle, &info)) {
        editor_hif_free(handle);
        errorOut = "failed to read HIF info";
        return false;
    }

    uint32_t pw = 0;
    uint32_t ph = 0;
    uint16_t* proxyPtr = nullptr;
    size_t proxyLen = 0;
    if (!editor_hif_build_proxy_f16(handle, kProxyMaxEdge, &pw, &ph, &proxyPtr, &proxyLen)) {
        const char* err = editor_hif_last_error();
        errorOut = err ? err : "failed to build proxy";
        editor_hif_free(handle);
        return false;
    }

    std::vector<uint16_t> proxyVec(proxyPtr, proxyPtr + proxyLen);
    editor_hif_free_u16_buf(proxyPtr, proxyLen);

    std::vector<uint8_t> exifVec;
    const uint8_t* exifPtr = nullptr;
    size_t exifLen = 0;
    if (editor_hif_get_exif(handle, &exifPtr, &exifLen) && exifPtr != nullptr && exifLen > 0) {
        exifVec.assign(exifPtr, exifPtr + exifLen);
    }

    std::lock_guard<std::mutex> lock(mutex_);
    kind_ = Kind::Hif;
    rustHandle_ = handle;
    exifTiff_ = std::move(exifVec);
    proxyRgba16f_ = std::move(proxyVec);
    meta_.width = info.width;
    meta_.height = info.height;
    meta_.proxyWidth = pw;
    meta_.proxyHeight = ph;
    meta_.bitDepth = info.bit_depth;
    meta_.chroma = info.chroma;
    meta_.primaries = info.primaries;
    meta_.transfer = info.transfer;
    meta_.isHlg = info.is_hlg != 0;
    meta_.isHdr = info.is_hlg != 0;
    meta_.isHeif = true;
    meta_.hasExif = !exifTiff_.empty();
    return true;
}

bool ImageStore::loadBitmap(
    uint32_t width,
    uint32_t height,
    const uint8_t* rgba8,
    size_t rgbaLen,
    uint32_t colorSpaceCode,
    const GainmapParams& gainmap,
    std::string& errorOut) {
    if (width == 0 || height == 0 || rgba8 == nullptr) {
        errorOut = "invalid bitmap input";
        return false;
    }
    size_t expected = static_cast<size_t>(width) * static_cast<size_t>(height) * 4u;
    if (rgbaLen < expected) {
        errorOut = "bitmap buffer smaller than dimensions";
        return false;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    clearLocked();

    bitmapRgba8_.assign(rgba8, rgba8 + expected);
    bitmapColorSpace_ = colorSpaceCode;
    gainmap_ = gainmap;

    kind_ = Kind::Bitmap;
    meta_.width = width;
    meta_.height = height;
    meta_.bitDepth = 8;
    meta_.chroma = 0;
    meta_.primaries = (colorSpaceCode == 1) ? 12u : ((colorSpaceCode == 2) ? 9u : 1u);
    meta_.transfer = 13u;
    meta_.isHlg = false;
    meta_.isHdr = gainmap.present &&
        (gainmap.ratioMax[0] > 1.05f || gainmap.ratioMax[1] > 1.05f || gainmap.ratioMax[2] > 1.05f);
    meta_.isHeif = false;
    meta_.hasExif = false;

    buildBitmapProxyLocked();
    return true;
}

void ImageStore::pixelToLinearP3Locked(uint32_t sx, uint32_t sy, float outP3[3]) const {
    size_t idx = (static_cast<size_t>(sy) * meta_.width + sx) * 4u;
    float r = srgbEotf(bitmapRgba8_[idx]);
    float g = srgbEotf(bitmapRgba8_[idx + 1]);
    float b = srgbEotf(bitmapRgba8_[idx + 2]);

    if (gainmap_.present && gainmap_.width > 0 && gainmap_.height > 0 && !gainmap_.pixels.empty()) {
        // Bilinear sample from Gainmap
        float gx = (static_cast<float>(sx) + 0.5f) * static_cast<float>(gainmap_.width) / static_cast<float>(meta_.width) - 0.5f;
        float gy = (static_cast<float>(sy) + 0.5f) * static_cast<float>(gainmap_.height) / static_cast<float>(meta_.height) - 0.5f;
        gx = std::max(0.0f, std::min(static_cast<float>(gainmap_.width - 1), gx));
        gy = std::max(0.0f, std::min(static_cast<float>(gainmap_.height - 1), gy));
        uint32_t x0 = static_cast<uint32_t>(gx);
        uint32_t y0 = static_cast<uint32_t>(gy);
        uint32_t x1 = std::min(gainmap_.width - 1, x0 + 1);
        uint32_t y1 = std::min(gainmap_.height - 1, y0 + 1);
        float fx = gx - static_cast<float>(x0);
        float fy = gy - static_cast<float>(y0);

        auto sampleGm = [&](uint32_t px, uint32_t py, int ch) -> float {
            size_t off = (static_cast<size_t>(py) * gainmap_.width + px) * gainmap_.channels;
            int actualCh = (gainmap_.channels == 1) ? 0 : ch;
            return static_cast<float>(gainmap_.pixels[off + actualCh]) / 255.0f;
        };

        float sdr[3] = {r, g, b};
        for (int c = 0; c < 3; ++c) {
            float g00 = sampleGm(x0, y0, c);
            float g10 = sampleGm(x1, y0, c);
            float g01 = sampleGm(x0, y1, c);
            float g11 = sampleGm(x1, y1, c);
            float gTop = g00 + fx * (g10 - g00);
            float gBot = g01 + fx * (g11 - g01);
            float gVal = std::max(0.0f, std::min(1.0f, gTop + fy * (gBot - gTop)));
            float gamma = std::max(0.01f, gainmap_.gamma[c]);
            float weight = std::pow(gVal, 1.0f / gamma);
            float logMin = std::log2(std::max(1e-5f, gainmap_.ratioMin[c]));
            float logMax = std::log2(std::max(1e-5f, gainmap_.ratioMax[c]));
            float gain = std::exp2(logMin * (1.0f - weight) + logMax * weight);
            sdr[c] = std::max(0.0f, (sdr[c] + gainmap_.epsilonSdr[c]) * gain - gainmap_.epsilonHdr[c]);
        }
        r = sdr[0];
        g = sdr[1];
        b = sdr[2];
    }

    if (bitmapColorSpace_ == 1) {
        outP3[0] = r;
        outP3[1] = g;
        outP3[2] = b;
    } else if (bitmapColorSpace_ == 2) {
        bt2020ToP3(r, g, b, outP3);
    } else {
        srgbToP3(r, g, b, outP3);
    }
}

void ImageStore::buildBitmapProxyLocked() {
    uint32_t dw = 0;
    uint32_t dh = 0;
    computeProxyDims(meta_.width, meta_.height, kProxyMaxEdge, dw, dh);
    meta_.proxyWidth = dw;
    meta_.proxyHeight = dh;
    proxyRgba16f_.resize(static_cast<size_t>(dw) * dh * 4u);

    for (uint32_t dy = 0; dy < dh; ++dy) {
        uint32_t y0 = (dy * meta_.height) / dh;
        uint32_t y1 = std::max(y0 + 1, ((dy + 1) * meta_.height) / dh);
        y1 = std::min(meta_.height, y1);
        for (uint32_t dx = 0; dx < dw; ++dx) {
            uint32_t x0 = (dx * meta_.width) / dw;
            uint32_t x1 = std::max(x0 + 1, ((dx + 1) * meta_.width) / dw);
            x1 = std::min(meta_.width, x1);
            float acc[3] = {0.0f, 0.0f, 0.0f};
            float cnt = static_cast<float>((y1 - y0) * (x1 - x0));
            for (uint32_t sy = y0; sy < y1; ++sy) {
                for (uint32_t sx = x0; sx < x1; ++sx) {
                    float p3[3];
                    pixelToLinearP3Locked(sx, sy, p3);
                    acc[0] += p3[0];
                    acc[1] += p3[1];
                    acc[2] += p3[2];
                }
            }
            float inv = 1.0f / cnt;
            size_t outOff = (static_cast<size_t>(dy) * dw + dx) * 4u;
            proxyRgba16f_[outOff] = floatToHalf(acc[0] * inv);
            proxyRgba16f_[outOff + 1] = floatToHalf(acc[1] * inv);
            proxyRgba16f_[outOff + 2] = floatToHalf(acc[2] * inv);
            proxyRgba16f_[outOff + 3] = kF16One;
        }
    }
}

bool ImageStore::hasImage() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return kind_ != Kind::None;
}

ActiveImageMetadata ImageStore::metadata() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return meta_;
}

std::vector<uint8_t> ImageStore::copyExifTiff() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return exifTiff_;
}

bool ImageStore::copyProxyF16(uint32_t& outW, uint32_t& outH, std::vector<uint16_t>& outPixels) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (kind_ == Kind::None || proxyRgba16f_.empty()) {
        return false;
    }
    outW = meta_.proxyWidth;
    outH = meta_.proxyHeight;
    outPixels = proxyRgba16f_;
    return true;
}

bool ImageStore::extractRoiF16(
    uint32_t x,
    uint32_t y,
    uint32_t w,
    uint32_t h,
    std::vector<uint16_t>& outPixels,
    std::string& errorOut) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (kind_ == Kind::None) {
        errorOut = "no active image";
        return false;
    }
    if (w == 0 || h == 0 || x + w > meta_.width || y + h > meta_.height) {
        errorOut = "ROI out of bounds";
        return false;
    }
    size_t needed = static_cast<size_t>(w) * static_cast<size_t>(h) * 4u;
    outPixels.resize(needed);

    if (kind_ == Kind::Hif) {
        if (!editor_hif_extract_roi_f16(rustHandle_, x, y, w, h, outPixels.data(), needed)) {
            const char* err = editor_hif_last_error();
            errorOut = err ? err : "Rust ROI extract failed";
            return false;
        }
        return true;
    }

    for (uint32_t ly = 0; ly < h; ++ly) {
        for (uint32_t lx = 0; lx < w; ++lx) {
            float p3[3];
            pixelToLinearP3Locked(x + lx, y + ly, p3);
            size_t outOff = (static_cast<size_t>(ly) * w + lx) * 4u;
            outPixels[outOff] = floatToHalf(p3[0]);
            outPixels[outOff + 1] = floatToHalf(p3[1]);
            outPixels[outOff + 2] = floatToHalf(p3[2]);
            outPixels[outOff + 3] = kF16One;
        }
    }
    return true;
}

} // namespace sony_editor
