#pragma once
#include "codec_ffi.h"
#include "decode_queue.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace sony_heif {

constexpr uint32_t kPrimariesBt709 = 1;
constexpr uint32_t kPrimariesBt2020 = 9;
constexpr uint32_t kPrimariesDisplayP3 = 12;
constexpr uint32_t kGainmapMinLongEdge = 512;

inline bool usesDisplayP3(const HifInfo& info) {
    return info.hlg != 0 || info.primaries == kPrimariesBt2020 || info.primaries == kPrimariesDisplayP3;
}

inline bool shouldGenerateGainmap(const HifInfo& info) {
    return info.hlg != 0 && std::max(info.width, info.height) > kGainmapMinLongEdge;
}

const std::array<uint8_t, 492>& displayP3IccProfile();

struct GainmapPayload {
    std::vector<uint8_t> imageBytes;
    float maxRatio = 1.0f;
};

struct GainmapCacheKey {
    uint64_t hash = 0;
    size_t size = 0;
    bool operator==(const GainmapCacheKey& other) const { return hash == other.hash && size == other.size; }
    bool valid() const { return size > 0; }
};

GainmapCacheKey computeGainmapCacheKey(const uint8_t* data, size_t size);
GainmapCacheKey computeGainmapCacheKey(const EncodedImage& encoded);

// Process-wide small LRU cache (capacity 8, ~0.9 MB/entry max) keyed by .HIF content hash+size.
// Stores both positive Gainmap payloads and negative (omitted flat HLG) entries so
// BitmapRegionDecoder::MakeFromStream hits immediately after preview without re-decoding 60MP.
bool lookupGainmapCache(const GainmapCacheKey& key, std::shared_ptr<const GainmapPayload>* outPayload);
void storeGainmapCache(const GainmapCacheKey& key, std::shared_ptr<const GainmapPayload> payload);
void clearGainmapCache();

struct SkColor4f {
    float r, g, b, a;
};

// Stable prefix of AOSP Skia SkGainmapInfo across Android 14 / 15 / 16 (0x00..0x5B).
// Trailing fields (e.g. Android 15/16 sk_sp<SkColorSpace> fGainmapMathColorSpace at 0x60)
// are deliberately never read or written to prevent cross-version stack corruption.
struct SkGainmapInfoPrefix {
    SkColor4f fGainmapRatioMin;
    SkColor4f fGainmapRatioMax;
    SkColor4f fGainmapGamma;
    SkColor4f fEpsilonSdr;
    SkColor4f fEpsilonHdr;
    float fDisplayRatioSdr;
    float fDisplayRatioHdr;
    int32_t fBaseImageType;
};

static_assert(sizeof(SkGainmapInfoPrefix) == 0x5c, "SkGainmapInfoPrefix ABI size");
static_assert(offsetof(SkGainmapInfoPrefix, fGainmapRatioMin) == 0x00, "fGainmapRatioMin offset");
static_assert(offsetof(SkGainmapInfoPrefix, fGainmapRatioMax) == 0x10, "fGainmapRatioMax offset");
static_assert(offsetof(SkGainmapInfoPrefix, fGainmapGamma) == 0x20, "fGainmapGamma offset");
static_assert(offsetof(SkGainmapInfoPrefix, fEpsilonSdr) == 0x30, "fEpsilonSdr offset");
static_assert(offsetof(SkGainmapInfoPrefix, fEpsilonHdr) == 0x40, "fEpsilonHdr offset");
static_assert(offsetof(SkGainmapInfoPrefix, fDisplayRatioSdr) == 0x50, "fDisplayRatioSdr offset");
static_assert(offsetof(SkGainmapInfoPrefix, fDisplayRatioHdr) == 0x54, "fDisplayRatioHdr offset");
static_assert(offsetof(SkGainmapInfoPrefix, fBaseImageType) == 0x58, "fBaseImageType offset");

struct GainmapHookSymbols {
    void* getGainmapAndroidCodec = nullptr;
    void* skDataMakeWithCopy = nullptr;
    void* skAndroidCodecMakeFromData = nullptr;
};

inline bool canInstallGainmapHook(int apiLevel, const GainmapHookSymbols& syms) {
    return apiLevel >= 34 &&
           syms.getGainmapAndroidCodec != nullptr &&
           syms.skDataMakeWithCopy != nullptr &&
           syms.skAndroidCodecMakeFromData != nullptr;
}

bool validateGainmapInfoFingerprint(const void* info);
bool writeGainmapInfo(void* info, float maxRatio);

struct PendingGainmapRequest {
    GainmapCacheKey key{};
    std::shared_ptr<const GainmapPayload> payload;
    EncodedImage encoded;
    bool fromDecode = false;
    bool valid() const { return payload != nullptr || key.valid(); }
};

// Registers an HLG Router right after init() so BitmapRegionDecoder::MakeFromStream can
// retrieve the Gainmap (from LRU cache or via lazy DecodeQueue fallback) before decode().
// Uses weak_ptr to EncodedImage so idle threads never pin 20MB .HIF buffers after ~Router().
void registerPendingInitForCurrentThread(
    const void* owner,
    std::shared_ptr<const std::atomic<bool>> alive,
    std::shared_ptr<std::atomic<bool>> consumed,
    const GainmapCacheKey& key,
    const EncodedImage& encoded);

// Registers a decoded HLG Gainmap payload on the current thread (BitmapFactory / ImageDecoder path).
void registerPendingGainmapForCurrentThread(
    const void* owner,
    std::shared_ptr<const std::atomic<bool>> alive,
    std::shared_ptr<std::atomic<bool>> consumed,
    const GainmapCacheKey& key,
    std::shared_ptr<const GainmapPayload> payload);

void touchPendingGainmapForCurrentThread(const void* owner);
void clearPendingGainmapForCurrentThread(const void* owner);

PendingGainmapRequest takePendingGainmapRequestForCurrentThread(
    std::chrono::milliseconds decodeMaxAge = std::chrono::milliseconds(2000),
    std::chrono::milliseconds initMaxAge = std::chrono::milliseconds(250));

// Resolves a taken request via: 1) already-decoded payload, 2) process-wide LRU cache,
// or 3) lazy DecodeQueue fallback (with main-thread ANR timeout guard on Android).
std::shared_ptr<const GainmapPayload> resolveGainmapPayload(
    const PendingGainmapRequest& request,
    const char** outSource = nullptr);

// Convenience helper preserving single-call consumption + resolution.
std::shared_ptr<const GainmapPayload> takePendingGainmapForCurrentThread(
    std::chrono::milliseconds decodeMaxAge = std::chrono::milliseconds(2000),
    std::chrono::milliseconds initMaxAge = std::chrono::milliseconds(250));

} // namespace sony_heif
