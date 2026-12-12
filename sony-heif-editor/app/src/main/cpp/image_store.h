#pragma once

#include "editor_codec_ffi.h"

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace sony_editor {

struct GainmapParams {
    bool present = false;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t channels = 1; // 1 (ALPHA_8) or 4 (RGBA_8888)
    float ratioMin[3] = {1.0f, 1.0f, 1.0f};
    float ratioMax[3] = {1.0f, 1.0f, 1.0f};
    float gamma[3] = {1.0f, 1.0f, 1.0f};
    float epsilonSdr[3] = {0.0f, 0.0f, 0.0f};
    float epsilonHdr[3] = {0.0f, 0.0f, 0.0f};
    float displayRatioFullHdr = 1.0f;
    std::vector<uint8_t> pixels;
};

struct ActiveImageMetadata {
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t proxyWidth = 0;
    uint32_t proxyHeight = 0;
    uint32_t bitDepth = 8;
    uint32_t chroma = 0;
    uint32_t primaries = 1;
    uint32_t transfer = 13;
    bool isHlg = false;
    bool isHdr = false;
    bool isHeif = false;
    bool hasExif = false;
};

class ImageStore {
public:
    static constexpr uint32_t kProxyMaxEdge = 2560;

    ImageStore() = default;
    ~ImageStore();

    ImageStore(const ImageStore&) = delete;
    ImageStore& operator=(const ImageStore&) = delete;

    void clear();

    bool loadHif(const uint8_t* data, size_t len, std::string& errorOut);

    bool loadBitmap(
        uint32_t width,
        uint32_t height,
        const uint8_t* rgba8,
        size_t rgbaLen,
        uint32_t colorSpaceCode, // 0=sRGB, 1=DisplayP3, 2=BT2020
        const GainmapParams& gainmap,
        std::string& errorOut);

    bool hasImage() const;
    ActiveImageMetadata metadata() const;
    std::vector<uint8_t> copyExifTiff() const;

    // Copies the pre-built 2560px Linear Display P3 RGBA16F proxy.
    bool copyProxyF16(uint32_t& outW, uint32_t& outH, std::vector<uint16_t>& outPixels) const;

    // Extracts a source rectangle (x, y, w, h) into Linear Display P3 RGBA16F.
    bool extractRoiF16(
        uint32_t x,
        uint32_t y,
        uint32_t w,
        uint32_t h,
        std::vector<uint16_t>& outPixels,
        std::string& errorOut) const;

private:
    enum class Kind { None, Hif, Bitmap };

    void clearLocked();
    void buildBitmapProxyLocked();
    void pixelToLinearP3Locked(uint32_t sx, uint32_t sy, float outP3[3]) const;

    mutable std::mutex mutex_;
    Kind kind_ = Kind::None;
    ActiveImageMetadata meta_{};

    // HIF backend
    void* rustHandle_ = nullptr;
    std::vector<uint8_t> exifTiff_;

    // Bitmap backend (JPG / PNG / Ultra HDR)
    std::vector<uint8_t> bitmapRgba8_;
    uint32_t bitmapColorSpace_ = 0;
    GainmapParams gainmap_{};

    // Shared 2560px Linear Display P3 RGBA16F proxy
    std::vector<uint16_t> proxyRgba16f_;
};

uint16_t floatToHalf(float x);

} // namespace sony_editor
