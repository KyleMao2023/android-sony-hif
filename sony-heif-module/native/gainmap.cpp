#include "gainmap.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <deque>
#include <mutex>
#ifdef __ANDROID__
#include <android/log.h>
#include <unistd.h>
#define GLOG(...) __android_log_print(ANDROID_LOG_INFO,"SonyHeif",__VA_ARGS__)
#else
#include <cstdio>
#define GLOG(...) do{}while(0)
#endif

namespace sony_heif {
namespace {

// Standard ICC v4.3 Display P3 (D65 white point Bradford-adapted to ICC D50,
// sRGB parametricCurveType functionType 3 transfer function, 'RGB ' data space).
// rXYZ + gXYZ + bXYZ equals ICC D50 [0x0000F6D6, 0x00010000, 0x0000D32D] exactly.
constexpr std::array<uint8_t, 492> kDisplayP3Icc = {
    0x00, 0x00, 0x01, 0xec, 0x00, 0x00, 0x00, 0x00, 0x04, 0x30, 0x00, 0x00, 0x6d, 0x6e, 0x74, 0x72,
    0x52, 0x47, 0x42, 0x20, 0x58, 0x59, 0x5a, 0x20, 0x07, 0xe8, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x61, 0x63, 0x73, 0x70, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xf6, 0xd6, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0xd3, 0x2d,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x0a, 0x64, 0x65, 0x73, 0x63, 0x00, 0x00, 0x00, 0xfc, 0x00, 0x00, 0x00, 0x30,
    0x63, 0x70, 0x72, 0x74, 0x00, 0x00, 0x01, 0x2c, 0x00, 0x00, 0x00, 0x22, 0x77, 0x74, 0x70, 0x74,
    0x00, 0x00, 0x01, 0x50, 0x00, 0x00, 0x00, 0x14, 0x72, 0x58, 0x59, 0x5a, 0x00, 0x00, 0x01, 0x64,
    0x00, 0x00, 0x00, 0x14, 0x67, 0x58, 0x59, 0x5a, 0x00, 0x00, 0x01, 0x78, 0x00, 0x00, 0x00, 0x14,
    0x62, 0x58, 0x59, 0x5a, 0x00, 0x00, 0x01, 0x8c, 0x00, 0x00, 0x00, 0x14, 0x72, 0x54, 0x52, 0x43,
    0x00, 0x00, 0x01, 0xa0, 0x00, 0x00, 0x00, 0x20, 0x67, 0x54, 0x52, 0x43, 0x00, 0x00, 0x01, 0xa0,
    0x00, 0x00, 0x00, 0x20, 0x62, 0x54, 0x52, 0x43, 0x00, 0x00, 0x01, 0xa0, 0x00, 0x00, 0x00, 0x20,
    0x63, 0x68, 0x61, 0x64, 0x00, 0x00, 0x01, 0xc0, 0x00, 0x00, 0x00, 0x2c, 0x6d, 0x6c, 0x75, 0x63,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x0c, 0x65, 0x6e, 0x55, 0x53,
    0x00, 0x00, 0x00, 0x14, 0x00, 0x00, 0x00, 0x1c, 0x00, 0x44, 0x00, 0x69, 0x00, 0x73, 0x00, 0x70,
    0x00, 0x6c, 0x00, 0x61, 0x00, 0x79, 0x00, 0x20, 0x00, 0x50, 0x00, 0x33, 0x6d, 0x6c, 0x75, 0x63,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x0c, 0x65, 0x6e, 0x55, 0x53,
    0x00, 0x00, 0x00, 0x06, 0x00, 0x00, 0x00, 0x1c, 0x00, 0x43, 0x00, 0x43, 0x00, 0x30, 0x00, 0x00,
    0x58, 0x59, 0x5a, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xf6, 0xd6, 0x00, 0x01, 0x00, 0x00,
    0x00, 0x00, 0xd3, 0x2d, 0x58, 0x59, 0x5a, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x83, 0xdf,
    0x00, 0x00, 0x3d, 0xbf, 0xff, 0xff, 0xff, 0xbb, 0x58, 0x59, 0x5a, 0x20, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x4a, 0xbf, 0x00, 0x00, 0xb1, 0x36, 0x00, 0x00, 0x0a, 0xb9, 0x58, 0x59, 0x5a, 0x20,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x28, 0x38, 0x00, 0x00, 0x11, 0x0b, 0x00, 0x00, 0xc8, 0xb9,
    0x70, 0x61, 0x72, 0x61, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x02, 0x66, 0x66,
    0x00, 0x00, 0xf2, 0xa7, 0x00, 0x00, 0x0d, 0x59, 0x00, 0x00, 0x13, 0xd0, 0x00, 0x00, 0x0a, 0x5b,
    0x73, 0x66, 0x33, 0x32, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x0c, 0x42, 0x00, 0x00, 0x05, 0xde,
    0xff, 0xff, 0xf3, 0x25, 0x00, 0x00, 0x07, 0x93, 0x00, 0x00, 0xfd, 0x90, 0xff, 0xff, 0xfb, 0xa1,
    0xff, 0xff, 0xfd, 0xa2, 0x00, 0x00, 0x03, 0xdc, 0x00, 0x00, 0xc0, 0x6e,
};

constexpr size_t kGainmapCacheCapacity = 8;

struct GainmapCacheEntry {
    GainmapCacheKey key{};
    std::shared_ptr<const GainmapPayload> payload; // nullptr = verified omitted (low HDR range)
};

struct GainmapLruCache {
    std::mutex mutex;
    std::deque<GainmapCacheEntry> entries;
};

GainmapLruCache& gainmapCache() {
    static GainmapLruCache cache;
    return cache;
}

struct PendingGainmapSlot {
    const void* owner = nullptr;
    std::shared_ptr<const std::atomic<bool>> alive;
    std::shared_ptr<std::atomic<bool>> consumed;
    GainmapCacheKey key{};
    std::weak_ptr<const std::vector<uint8_t>> encoded;
    std::shared_ptr<const GainmapPayload> payload;
    bool fromDecode = false;
    std::chrono::steady_clock::time_point lastActivity{};

    void reset() {
        owner = nullptr;
        alive.reset();
        consumed.reset();
        key = {};
        encoded.reset();
        payload.reset();
        fromDecode = false;
        lastActivity = {};
    }
};

thread_local PendingGainmapSlot gPendingGainmap;

bool color4Eq(const SkColor4f& c, float r, float g, float b, float a) {
    return c.r == r && c.g == g && c.b == b && c.a == a;
}

bool isValidPayload(const std::shared_ptr<const GainmapPayload>& p) {
    return p && !p->imageBytes.empty() && std::isfinite(p->maxRatio) && p->maxRatio > 1.0f;
}

} // namespace

const std::array<uint8_t, 492>& displayP3IccProfile() {
    return kDisplayP3Icc;
}

GainmapCacheKey computeGainmapCacheKey(const uint8_t* data, size_t size) {
    if (!data || size == 0) return {};
    uint64_t hash = 14695981039346656037ull;
    for (size_t i = 0; i < size; ++i) {
        hash = (hash ^ data[i]) * 1099511628211ull;
    }
    return GainmapCacheKey{hash, size};
}

GainmapCacheKey computeGainmapCacheKey(const EncodedImage& encoded) {
    if (!encoded || encoded->empty()) return {};
    return computeGainmapCacheKey(encoded->data(), encoded->size());
}

bool lookupGainmapCache(const GainmapCacheKey& key, std::shared_ptr<const GainmapPayload>* outPayload) {
    if (!key.valid()) return false;
    auto& cache = gainmapCache();
    std::lock_guard<std::mutex> lock(cache.mutex);
    for (auto it = cache.entries.begin(); it != cache.entries.end(); ++it) {
        if (it->key == key) {
            GainmapCacheEntry entry = std::move(*it);
            cache.entries.erase(it);
            cache.entries.push_front(entry);
            if (outPayload) *outPayload = entry.payload;
            return true;
        }
    }
    return false;
}

void storeGainmapCache(const GainmapCacheKey& key, std::shared_ptr<const GainmapPayload> payload) {
    if (!key.valid()) return;
    if (payload && !isValidPayload(payload)) payload.reset();
    auto& cache = gainmapCache();
    std::lock_guard<std::mutex> lock(cache.mutex);
    for (auto it = cache.entries.begin(); it != cache.entries.end(); ++it) {
        if (it->key == key) {
            cache.entries.erase(it);
            break;
        }
    }
    cache.entries.push_front(GainmapCacheEntry{key, std::move(payload)});
    while (cache.entries.size() > kGainmapCacheCapacity) {
        cache.entries.pop_back();
    }
}

void clearGainmapCache() {
    auto& cache = gainmapCache();
    std::lock_guard<std::mutex> lock(cache.mutex);
    cache.entries.clear();
}

bool validateGainmapInfoFingerprint(const void* info) {
    if (!info) return false;
    SkGainmapInfoPrefix prefix{};
    std::memcpy(&prefix, info, sizeof(prefix));
    return color4Eq(prefix.fGainmapRatioMin, 1.0f, 1.0f, 1.0f, 1.0f) &&
           color4Eq(prefix.fGainmapRatioMax, 2.0f, 2.0f, 2.0f, 1.0f) &&
           color4Eq(prefix.fGainmapGamma, 1.0f, 1.0f, 1.0f, 1.0f) &&
           color4Eq(prefix.fEpsilonSdr, 0.0f, 0.0f, 0.0f, 1.0f) &&
           color4Eq(prefix.fEpsilonHdr, 0.0f, 0.0f, 0.0f, 1.0f) &&
           prefix.fDisplayRatioSdr == 1.0f &&
           prefix.fDisplayRatioHdr == 2.0f &&
           prefix.fBaseImageType == 0;
}

bool writeGainmapInfo(void* info, float maxRatio) {
    if (!info || !std::isfinite(maxRatio) || maxRatio <= 1.0f) return false;
    SkGainmapInfoPrefix prefix{};
    prefix.fGainmapRatioMin = {1.0f, 1.0f, 1.0f, 1.0f};
    prefix.fGainmapRatioMax = {maxRatio, maxRatio, maxRatio, 1.0f};
    prefix.fGainmapGamma = {1.0f, 1.0f, 1.0f, 1.0f};
    prefix.fEpsilonSdr = {0.0f, 0.0f, 0.0f, 1.0f};
    prefix.fEpsilonHdr = {0.0f, 0.0f, 0.0f, 1.0f};
    prefix.fDisplayRatioSdr = 1.0f;
    prefix.fDisplayRatioHdr = maxRatio;
    prefix.fBaseImageType = 0; // SkGainmapInfo::BaseImageType::kSDR
    std::memcpy(info, &prefix, sizeof(prefix));
    return true;
}

void registerPendingInitForCurrentThread(
    const void* owner,
    std::shared_ptr<const std::atomic<bool>> alive,
    std::shared_ptr<std::atomic<bool>> consumed,
    const GainmapCacheKey& key,
    const EncodedImage& encoded) {
    if (!owner || !alive || !key.valid() || !encoded || encoded->empty()) {
        gPendingGainmap.reset();
        return;
    }
    gPendingGainmap.owner = owner;
    gPendingGainmap.alive = std::move(alive);
    gPendingGainmap.consumed = std::move(consumed);
    gPendingGainmap.key = key;
    gPendingGainmap.encoded = encoded;
    gPendingGainmap.payload.reset();
    gPendingGainmap.fromDecode = false;
    gPendingGainmap.lastActivity = std::chrono::steady_clock::now();
}

void registerPendingGainmapForCurrentThread(
    const void* owner,
    std::shared_ptr<const std::atomic<bool>> alive,
    std::shared_ptr<std::atomic<bool>> consumed,
    const GainmapCacheKey& key,
    std::shared_ptr<const GainmapPayload> payload) {
    if (!owner || !alive || !isValidPayload(payload)) {
        gPendingGainmap.reset();
        return;
    }
    gPendingGainmap.owner = owner;
    gPendingGainmap.alive = std::move(alive);
    gPendingGainmap.consumed = std::move(consumed);
    gPendingGainmap.key = key;
    gPendingGainmap.encoded.reset();
    gPendingGainmap.payload = std::move(payload);
    gPendingGainmap.fromDecode = true;
    gPendingGainmap.lastActivity = std::chrono::steady_clock::now();
}

void touchPendingGainmapForCurrentThread(const void* owner) {
    if (owner && gPendingGainmap.owner == owner &&
        (gPendingGainmap.payload || gPendingGainmap.key.valid())) {
        gPendingGainmap.lastActivity = std::chrono::steady_clock::now();
    }
}

void clearPendingGainmapForCurrentThread(const void* owner) {
    if (!owner || gPendingGainmap.owner == owner) {
        gPendingGainmap.reset();
    }
}

PendingGainmapRequest takePendingGainmapRequestForCurrentThread(
    std::chrono::milliseconds decodeMaxAge,
    std::chrono::milliseconds initMaxAge) {
    PendingGainmapRequest req{};
    if (!gPendingGainmap.owner || !gPendingGainmap.alive) {
        gPendingGainmap.reset();
        return req;
    }
    if (!gPendingGainmap.alive->load(std::memory_order_acquire)) {
        gPendingGainmap.reset();
        return req;
    }
    const auto now = std::chrono::steady_clock::now();
    const auto maxAge = gPendingGainmap.fromDecode ? decodeMaxAge : initMaxAge;
    if (now - gPendingGainmap.lastActivity > maxAge) {
        gPendingGainmap.reset();
        return req;
    }
    if (gPendingGainmap.consumed) {
        gPendingGainmap.consumed->store(true, std::memory_order_release);
    }
    req.key = gPendingGainmap.key;
    req.payload = std::move(gPendingGainmap.payload);
    req.encoded = gPendingGainmap.encoded.lock();
    req.fromDecode = gPendingGainmap.fromDecode;
    gPendingGainmap.reset();
    return req;
}

std::shared_ptr<const GainmapPayload> resolveGainmapPayload(
    const PendingGainmapRequest& request,
    const char** outSource) {
    if (isValidPayload(request.payload)) {
        if (outSource) *outSource = "decode";
        return request.payload;
    }
    std::shared_ptr<const GainmapPayload> cached;
    if (request.key.valid() && lookupGainmapCache(request.key, &cached)) {
        if (outSource) *outSource = isValidPayload(cached) ? "cache-hit" : "cache-omitted";
        return isValidPayload(cached) ? cached : nullptr;
    }
    if (!request.encoded || request.encoded->empty()) {
        if (outSource) *outSource = "unavailable";
        return nullptr;
    }
    // Cold-cache lazy decode fallback (e.g. BitmapRegionDecoder created before preview decoded).
    auto encoded = request.encoded;
    auto timeout = std::chrono::milliseconds(15000);
#ifdef __ANDROID__
    if (gettid() == getpid()) timeout = std::chrono::milliseconds(250);
#endif
    auto result = processDecodeQueue().acquire(encoded, timeout);
    if (!result.image) {
        GLOG("lazy Gainmap decode failed: %s (elapsed=%llu ms)",
             result.error.data(), static_cast<unsigned long long>(result.elapsedMs));
        if (outSource) *outSource = "lazy-failed";
        return nullptr;
    }
    const uint8_t* gmData = nullptr;
    size_t gmLen = 0;
    float gmMaxRatio = 1.0f;
    int gmStatus = sony_hif_gainmap(result.image->get(), &gmData, &gmLen, &gmMaxRatio);
    if (gmStatus == 1 && gmData && gmLen > 0 && std::isfinite(gmMaxRatio) && gmMaxRatio > 1.0f) {
        try {
            auto payload = std::make_shared<GainmapPayload>();
            payload->imageBytes.assign(gmData, gmData + gmLen);
            payload->maxRatio = gmMaxRatio;
            storeGainmapCache(request.key, payload);
            if (outSource) *outSource = result.reused ? "lazy-shared" : "lazy-decode";
            return payload;
        } catch (...) {
            if (outSource) *outSource = "lazy-oom";
            return nullptr;
        }
    }
    if (gmStatus == 0) {
        storeGainmapCache(request.key, nullptr);
        if (outSource) *outSource = "lazy-omitted";
        return nullptr;
    }
    if (outSource) *outSource = "lazy-error";
    return nullptr;
}

std::shared_ptr<const GainmapPayload> takePendingGainmapForCurrentThread(
    std::chrono::milliseconds decodeMaxAge,
    std::chrono::milliseconds initMaxAge) {
    auto req = takePendingGainmapRequestForCurrentThread(decodeMaxAge, initMaxAge);
    if (!req.valid()) return nullptr;
    return resolveGainmapPayload(req, nullptr);
}

} // namespace sony_heif
