#include "gainmap.h"
#include "router.h"
#include "codec_ffi.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <thread>
#include <vector>

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "FAIL %s at line %d\n", #expr, __LINE__); return 1; } } while (0)

namespace {

uint32_t readBe32(const uint8_t* p) {
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
}

class MemStream final : public HeifStream {
public:
    explicit MemStream(std::vector<uint8_t> data) : data_(std::move(data)) {}
    size_t read(void* dst, size_t n) override {
        n = std::min(n, data_.size() - pos_);
        if (dst && n) std::memcpy(dst, data_.data() + pos_, n);
        pos_ += n;
        return n;
    }
    bool rewind() override { pos_ = 0; return true; }
    bool seek(size_t p) override { if (p > data_.size()) return false; pos_ = p; return true; }
    bool hasLength() const override { return true; }
    size_t getLength() const override { return data_.size(); }
private:
    std::vector<uint8_t> data_;
    size_t pos_ = 0;
};

class DummyOriginal final : public HeifDecoder {
public:
    bool getEncodedColor(HeifEncodedColor*) const override { return false; }
    bool setOutputColor(HeifColorFormat) override { return true; }
    bool init(HeifStream* input, HeifFrameInfo*) override { input_.reset(input); return true; }
    bool getSequenceInfo(HeifFrameInfo*, size_t*) override { return false; }
    bool decode(HeifFrameInfo*) override { return true; }
    bool decodeSequence(int, HeifFrameInfo*) override { return false; }
    bool getScanline(uint8_t*) override { return false; }
    size_t skipScanlines(size_t) override { return 0; }
    uint32_t getColorDepth() override { return 8; }
private:
    std::unique_ptr<HeifStream> input_;
};

HeifDecoder* dummyFactory() { return new DummyOriginal(); }

struct FakeDecoded {
    HifInfo info;
    std::vector<uint8_t> gainmap;
    float maxRatio;
};

HifInfo gNextProbe{};
std::vector<uint8_t> gNextGainmap;
float gNextMaxRatio = 1.0f;
int gLiveDecoded = 0;
int gDecodeCalls = 0;

std::vector<uint8_t> makeSonyHeader(uint8_t tagByte) {
    // 40-byte Sony ftyp box with 'heix' major brand and 'SHIF' compatible brand.
    return {
        0, 0, 0, 40, 'f', 't', 'y', 'p',
        'h', 'e', 'i', 'x', 0, 0, 0, 0,
        'm', 'i', 'f', '1', 'h', 'e', 'i', 'x',
        'm', 'i', 'a', 'f', 't', 'm', 'a', 'p',
        'S', 'H', 'I', 'F', tagByte, 0, 0, 0
    };
}

} // namespace

extern "C" int sony_hif_probe(const uint8_t*, size_t, HifInfo* out) {
    *out = gNextProbe;
    return 0;
}
extern "C" void* sony_hif_decode(const uint8_t*, size_t) {
    ++gLiveDecoded;
    ++gDecodeCalls;
    return new FakeDecoded{gNextProbe, gNextGainmap, gNextMaxRatio};
}
extern "C" int sony_hif_row(const void*, uint32_t, uint32_t, uint8_t* dst, size_t len) {
    std::memset(dst, 0x80, len);
    return 0;
}
extern "C" int sony_hif_gainmap(const void* raw, const uint8_t** data, size_t* len, float* ratio) {
    auto* d = static_cast<const FakeDecoded*>(raw);
    if (!d || d->gainmap.empty() || !(d->maxRatio > 1.0f)) {
        *data = nullptr; *len = 0; *ratio = 1.0f;
        return 0;
    }
    *data = d->gainmap.data();
    *len = d->gainmap.size();
    *ratio = d->maxRatio;
    return 1;
}
extern "C" void sony_hif_free(void* raw) {
    delete static_cast<FakeDecoded*>(raw);
    --gLiveDecoded;
}
extern "C" const char* sony_hif_last_error() { return ""; }

int main() {
    // 1. Validate Display P3 ICC profile binary header and D50 primary sum.
    {
        const auto& icc = sony_heif::displayP3IccProfile();
        CHECK(readBe32(icc.data() + 0) == icc.size());
        CHECK(readBe32(icc.data() + 16) == 0x52474220u); // 'RGB ' checked by SkHeifCodec
        CHECK(readBe32(icc.data() + 20) == 0x58595A20u); // 'XYZ '
        CHECK(readBe32(icc.data() + 36) == 0x61637370u); // 'acsp'
        uint32_t tagCount = readBe32(icc.data() + 128);
        CHECK(tagCount == 10);
        int32_t sumX = 0, sumY = 0, sumZ = 0;
        int xyzFound = 0, trcFound = 0;
        for (uint32_t i = 0; i < tagCount; ++i) {
            const uint8_t* rec = icc.data() + 132 + i * 12;
            uint32_t sig = readBe32(rec);
            uint32_t off = readBe32(rec + 4);
            uint32_t sz = readBe32(rec + 8);
            CHECK(off + sz <= icc.size());
            if (sig == 0x7258595Au || sig == 0x6758595Au || sig == 0x6258595Au) { // rXYZ/gXYZ/bXYZ
                CHECK(sz == 20 && readBe32(icc.data() + off) == 0x58595A20u);
                sumX += static_cast<int32_t>(readBe32(icc.data() + off + 8));
                sumY += static_cast<int32_t>(readBe32(icc.data() + off + 12));
                sumZ += static_cast<int32_t>(readBe32(icc.data() + off + 16));
                ++xyzFound;
            }
            if (sig == 0x72545243u || sig == 0x67545243u || sig == 0x62545243u) { // rTRC/gTRC/bTRC
                CHECK(sz == 32 && readBe32(icc.data() + off) == 0x70617261u); // 'para'
                ++trcFound;
            }
        }
        CHECK(xyzFound == 3 && trcFound == 3);
        CHECK(sumX == 0x0000F6D6 && sumY == 0x00010000 && sumZ == 0x0000D32D);
    }

    // 2. Validate SkGainmapInfo ABI fingerprint verification & bounded prefix writes.
    {
        struct PaddedGainmapInfo {
            sony_heif::SkGainmapInfoPrefix prefix;
            uint64_t trailingCanary;
        };
        PaddedGainmapInfo info{};
        info.prefix.fGainmapRatioMin = {1.f, 1.f, 1.f, 1.f};
        info.prefix.fGainmapRatioMax = {2.f, 2.f, 2.f, 1.f};
        info.prefix.fGainmapGamma = {1.f, 1.f, 1.f, 1.f};
        info.prefix.fEpsilonSdr = {0.f, 0.f, 0.f, 1.f};
        info.prefix.fEpsilonHdr = {0.f, 0.f, 0.f, 1.f};
        info.prefix.fDisplayRatioSdr = 1.f;
        info.prefix.fDisplayRatioHdr = 2.f;
        info.prefix.fBaseImageType = 0;
        info.trailingCanary = 0xDEADBEEFCAFEBABEull;

        CHECK(sony_heif::validateGainmapInfoFingerprint(&info.prefix));
        CHECK(sony_heif::writeGainmapInfo(&info.prefix, 5.0f));
        CHECK(info.prefix.fGainmapRatioMax.r == 5.0f && info.prefix.fGainmapRatioMax.g == 5.0f &&
              info.prefix.fGainmapRatioMax.b == 5.0f && info.prefix.fGainmapRatioMax.a == 1.0f);
        CHECK(info.prefix.fDisplayRatioSdr == 1.0f && info.prefix.fDisplayRatioHdr == 5.0f);
        CHECK(info.prefix.fBaseImageType == 0);
        CHECK(info.trailingCanary == 0xDEADBEEFCAFEBABEull);

        // Once mutated (or layout shifted), fingerprint must fail.
        CHECK(!sony_heif::validateGainmapInfoFingerprint(&info.prefix));
        CHECK(!sony_heif::validateGainmapInfoFingerprint(nullptr));

        // BaseImageType mismatch must fail.
        PaddedGainmapInfo bad = {};
        bad.prefix.fGainmapRatioMin = {1.f, 1.f, 1.f, 1.f};
        bad.prefix.fGainmapRatioMax = {2.f, 2.f, 2.f, 1.f};
        bad.prefix.fGainmapGamma = {1.f, 1.f, 1.f, 1.f};
        bad.prefix.fEpsilonSdr = {0.f, 0.f, 0.f, 1.f};
        bad.prefix.fEpsilonHdr = {0.f, 0.f, 0.f, 1.f};
        bad.prefix.fDisplayRatioSdr = 1.f;
        bad.prefix.fDisplayRatioHdr = 2.f;
        bad.prefix.fBaseImageType = 1;
        CHECK(!sony_heif::validateGainmapInfoFingerprint(&bad.prefix));
    }

    // 3. Validate API level & symbol availability degradation gate.
    {
        int dummy = 0;
        sony_heif::GainmapHookSymbols all{&dummy, &dummy, &dummy};
        sony_heif::GainmapHookSymbols miss1{nullptr, &dummy, &dummy};
        sony_heif::GainmapHookSymbols miss2{&dummy, nullptr, &dummy};
        sony_heif::GainmapHookSymbols miss3{&dummy, &dummy, nullptr};
        CHECK(!sony_heif::canInstallGainmapHook(33, all));
        CHECK(sony_heif::canInstallGainmapHook(34, all));
        CHECK(sony_heif::canInstallGainmapHook(36, all));
        CHECK(!sony_heif::canInstallGainmapHook(36, miss1));
        CHECK(!sony_heif::canInstallGainmapHook(36, miss2));
        CHECK(!sony_heif::canInstallGainmapHook(36, miss3));
    }

    // 4. Router: HLG BT.2020 (>512px long edge) injects Display P3 ICC, does not decode on init() alone,
    //    and retains Gainmap even after final scanline releases pixels.
    {
        sony_heif::clearGainmapCache();
        gDecodeCalls = 0;
        gNextProbe = HifInfo{640, 2, 10, 2, 1, sony_heif::kPrimariesBt2020, 1, 1, 640, 2};
        gNextGainmap = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
        gNextMaxRatio = 3.5f;
        // 4a. inJustDecodeBounds=true pattern: init() followed by destroy must NEVER trigger decode()
        //     and must leave zero pending Gainmap on the thread.
        {
            std::unique_ptr<HeifDecoder> boundsOnly(sony_heif_create_decoder(dummyFactory));
            HeifFrameInfo frame{};
            CHECK(boundsOnly->init(new MemStream(makeSonyHeader(1)), &frame));
            CHECK(frame.mIccData.size() == sony_heif::displayP3IccProfile().size());
            CHECK(std::memcmp(frame.mIccData.data(), sony_heif::displayP3IccProfile().data(), frame.mIccData.size()) == 0);
            CHECK(gDecodeCalls == 0);
        }
        CHECK(!sony_heif::takePendingGainmapRequestForCurrentThread().valid());

        // 4b. Normal preview decode populates LRU cache and returns source="decode".
        std::unique_ptr<HeifDecoder> decoder(sony_heif_create_decoder(dummyFactory));
        HeifFrameInfo frame{};
        CHECK(decoder->init(new MemStream(makeSonyHeader(1)), &frame));
        CHECK(decoder->setOutputColor(kHeifColorFormat_RGBA_8888));
        CHECK(decoder->decode(&frame));
        CHECK(gLiveDecoded == 1 && gDecodeCalls == 1);
        std::vector<uint8_t> row(640 * 4);
        CHECK(decoder->getScanline(row.data()));
        CHECK(decoder->getScanline(row.data()));
        // Final scanline must have released the large pixel buffer, while Gainmap stays ready for Skia!
        CHECK(gLiveDecoded == 0);
        const char* source = nullptr;
        auto req = sony_heif::takePendingGainmapRequestForCurrentThread();
        CHECK(req.valid() && req.fromDecode);
        auto payload = sony_heif::resolveGainmapPayload(req, &source);
        CHECK(payload && payload->imageBytes == gNextGainmap && payload->maxRatio == 3.5f);
        CHECK(source && std::strcmp(source, "decode") == 0);
        // Consume-once: second call must return invalid so a subsequent JPEG never steals it.
        CHECK(!sony_heif::takePendingGainmapRequestForCurrentThread().valid());
    }

    // 4c. BitmapRegionDecoder warm path (another thread calls init() then getGainmapAndroidCodec BEFORE decode()):
    //     must hit process-wide LRU cache in 0ms with ZERO extra decode, and later decodeRegion() must not re-arm TLS.
    {
        bool threadOk = false;
        std::thread regionThread([&] {
            std::unique_ptr<HeifDecoder> regionDecoder(sony_heif_create_decoder(dummyFactory));
            HeifFrameInfo frame{};
            if (!regionDecoder->init(new MemStream(makeSonyHeader(1)), &frame)) return;
            const char* source = nullptr;
            auto req = sony_heif::takePendingGainmapRequestForCurrentThread();
            if (!req.valid() || req.fromDecode) return;
            auto payload = sony_heif::resolveGainmapPayload(req, &source);
            if (!payload || payload->imageBytes != gNextGainmap || payload->maxRatio != 3.5f) return;
            if (!source || std::strcmp(source, "cache-hit") != 0) return;
            if (gDecodeCalls != 1) return; // Zero re-decode!
            // Subsequent decodeRegion() calls decode() on the same Router: must NOT re-arm TLS.
            if (!regionDecoder->setOutputColor(kHeifColorFormat_RGBA_8888)) return;
            if (!regionDecoder->decode(&frame)) return;
            if (sony_heif::takePendingGainmapRequestForCurrentThread().valid()) return;
            threadOk = true;
        });
        regionThread.join();
        CHECK(threadOk);
        CHECK(gLiveDecoded == 0);
    }

    // 4d. BitmapRegionDecoder cold path (cache miss): lazy decode via DecodeQueue, populates LRU cache,
    //     immediately releases large pixel buffer, and subsequent RegionDecoder hits cache with zero re-decode.
    {
        sony_heif::clearGainmapCache();
        gDecodeCalls = 0;
        gNextProbe = HifInfo{640, 2, 10, 2, 1, sony_heif::kPrimariesBt2020, 1, 1, 640, 2};
        gNextGainmap = {0x89, 'P', 'N', 'G', 1, 2, 3, 4};
        gNextMaxRatio = 2.8f;
        {
            std::unique_ptr<HeifDecoder> coldRegion(sony_heif_create_decoder(dummyFactory));
            HeifFrameInfo frame{};
            CHECK(coldRegion->init(new MemStream(makeSonyHeader(10)), &frame));
            CHECK(gDecodeCalls == 0);
            const char* source = nullptr;
            auto req = sony_heif::takePendingGainmapRequestForCurrentThread();
            CHECK(req.valid() && !req.fromDecode);
            auto payload = sony_heif::resolveGainmapPayload(req, &source);
            CHECK(payload && payload->imageBytes == gNextGainmap && payload->maxRatio == 2.8f);
            CHECK(source && std::strcmp(source, "lazy-decode") == 0);
            CHECK(gDecodeCalls == 1 && gLiveDecoded == 0);
        }
        // Second BitmapRegionDecoder on same file now hits LRU cache without decoding again.
        {
            std::unique_ptr<HeifDecoder> warmRegion(sony_heif_create_decoder(dummyFactory));
            HeifFrameInfo frame{};
            CHECK(warmRegion->init(new MemStream(makeSonyHeader(10)), &frame));
            const char* source = nullptr;
            auto req = sony_heif::takePendingGainmapRequestForCurrentThread();
            auto payload = sony_heif::resolveGainmapPayload(req, &source);
            CHECK(payload && payload->imageBytes == gNextGainmap && payload->maxRatio == 2.8f);
            CHECK(source && std::strcmp(source, "cache-hit") == 0);
            CHECK(gDecodeCalls == 1);
        }
    }

    // 4e. Negative LRU cache for flat HLG photos (omitted Gainmap): RegionDecoder avoids redundant lazy decode.
    {
        sony_heif::clearGainmapCache();
        gDecodeCalls = 0;
        gNextProbe = HifInfo{640, 2, 10, 2, 1, sony_heif::kPrimariesBt2020, 1, 1, 640, 2};
        gNextGainmap.clear();
        gNextMaxRatio = 1.0f;
        {
            std::unique_ptr<HeifDecoder> coldFlat(sony_heif_create_decoder(dummyFactory));
            HeifFrameInfo frame{};
            CHECK(coldFlat->init(new MemStream(makeSonyHeader(11)), &frame));
            const char* source = nullptr;
            auto req = sony_heif::takePendingGainmapRequestForCurrentThread();
            auto payload = sony_heif::resolveGainmapPayload(req, &source);
            CHECK(!payload && source && std::strcmp(source, "lazy-omitted") == 0);
            CHECK(gDecodeCalls == 1 && gLiveDecoded == 0);
        }
        {
            std::unique_ptr<HeifDecoder> secondFlat(sony_heif_create_decoder(dummyFactory));
            HeifFrameInfo frame{};
            CHECK(secondFlat->init(new MemStream(makeSonyHeader(11)), &frame));
            const char* source = nullptr;
            auto req = sony_heif::takePendingGainmapRequestForCurrentThread();
            auto payload = sony_heif::resolveGainmapPayload(req, &source);
            CHECK(!payload && source && std::strcmp(source, "cache-omitted") == 0);
            CHECK(gDecodeCalls == 1); // Negative cache prevented redundant lazy decode!
        }
    }

    // 4f. LRU cache eviction & promotion (capacity = 8).
    {
        sony_heif::clearGainmapCache();
        for (uint64_t i = 1; i <= 8; ++i) {
            auto p = std::make_shared<sony_heif::GainmapPayload>(sony_heif::GainmapPayload{{uint8_t(i)}, 2.0f});
            sony_heif::storeGainmapCache({i, 40}, p);
        }
        // Touch key 1 so key 2 becomes LRU.
        std::shared_ptr<const sony_heif::GainmapPayload> out;
        CHECK(sony_heif::lookupGainmapCache({1, 40}, &out) && out && out->imageBytes[0] == 1);
        // Insert key 9 -> evicts key 2, keeps key 1 and 3..9.
        auto p9 = std::make_shared<sony_heif::GainmapPayload>(sony_heif::GainmapPayload{{9}, 2.0f});
        sony_heif::storeGainmapCache({9, 40}, p9);
        CHECK(!sony_heif::lookupGainmapCache({2, 40}, &out));
        CHECK(sony_heif::lookupGainmapCache({1, 40}, &out) && out && out->imageBytes[0] == 1);
        CHECK(sony_heif::lookupGainmapCache({9, 40}, &out) && out && out->imageBytes[0] == 9);
        sony_heif::clearGainmapCache();
    }

    // 4g. Small HLG thumbnails (<=512px long edge, e.g. 320x212) still emit Display P3 ICC,
    //     but must skip pending Gainmap registration and must not evict full-photo LRU cache entries.
    {
        CHECK(!sony_heif::shouldGenerateGainmap(HifInfo{320, 212, 10, 1, 1, sony_heif::kPrimariesBt2020, 1, 1, 320, 212}));
        CHECK(!sony_heif::shouldGenerateGainmap(HifInfo{212, 320, 10, 1, 1, sony_heif::kPrimariesBt2020, 1, 1, 212, 320}));
        CHECK(!sony_heif::shouldGenerateGainmap(HifInfo{512, 340, 10, 1, 1, sony_heif::kPrimariesBt2020, 1, 1, 512, 340}));
        CHECK(sony_heif::shouldGenerateGainmap(HifInfo{513, 340, 10, 2, 1, sony_heif::kPrimariesBt2020, 1, 1, 513, 340}));
        CHECK(sony_heif::shouldGenerateGainmap(HifInfo{1080, 1616, 10, 2, 1, sony_heif::kPrimariesBt2020, 1, 1, 1080, 1616}));
        CHECK(!sony_heif::shouldGenerateGainmap(HifInfo{1616, 1080, 10, 2, 0, sony_heif::kPrimariesBt709, 1, 1, 1616, 1080}));

        sony_heif::clearGainmapCache();
        auto hotFullPhoto = std::make_shared<sony_heif::GainmapPayload>(sony_heif::GainmapPayload{{0xAA, 0xBB}, 3.2f});
        sony_heif::storeGainmapCache({777, 40}, hotFullPhoto);

        gNextProbe = HifInfo{320, 212, 10, 1, 1, sony_heif::kPrimariesBt2020, 1, 1, 320, 212};
        gNextGainmap.clear();
        gNextMaxRatio = 1.0f;
        for (uint8_t tag = 20; tag < 30; ++tag) {
            std::unique_ptr<HeifDecoder> thumbDecoder(sony_heif_create_decoder(dummyFactory));
            HeifFrameInfo frame{};
            CHECK(thumbDecoder->init(new MemStream(makeSonyHeader(tag)), &frame));
            CHECK(frame.mIccData.size() == sony_heif::displayP3IccProfile().size());
            CHECK(!sony_heif::takePendingGainmapRequestForCurrentThread().valid());
            CHECK(thumbDecoder->setOutputColor(kHeifColorFormat_RGBA_8888));
            CHECK(thumbDecoder->decode(&frame));
            CHECK(!sony_heif::takePendingGainmapRequestForCurrentThread().valid());
        }
        std::shared_ptr<const sony_heif::GainmapPayload> stillCached;
        CHECK(sony_heif::lookupGainmapCache({777, 40}, &stillCached));
        CHECK(stillCached && stillCached->imageBytes == hotFullPhoto->imageBytes);
        sony_heif::clearGainmapCache();
    }

    // 5. Router: sRGB non-HLG Sony HIF must NOT emit Display P3 ICC and must NOT arm Gainmap.
    {
        gNextProbe = HifInfo{4, 2, 10, 1, 0, sony_heif::kPrimariesBt709, 1, 1, 4, 2};
        gNextGainmap.clear();
        gNextMaxRatio = 1.0f;
        std::unique_ptr<HeifDecoder> decoder(sony_heif_create_decoder(dummyFactory));
        HeifFrameInfo frame{};
        frame.mIccData = {1, 2, 3}; // pre-populated noise must be cleared
        CHECK(decoder->init(new MemStream(makeSonyHeader(2)), &frame));
        CHECK(frame.mIccData.empty());
        CHECK(decoder->setOutputColor(kHeifColorFormat_RGBA_8888));
        CHECK(decoder->decode(&frame));
        CHECK(frame.mIccData.empty());
        CHECK(!sony_heif::takePendingGainmapForCurrentThread());
    }

    // 6. Router: non-HLG BT.2020 Sony HIF emits Display P3 ICC, but no Gainmap.
    {
        gNextProbe = HifInfo{4, 2, 10, 2, 0, sony_heif::kPrimariesBt2020, 1, 1, 4, 2};
        gNextGainmap.clear();
        gNextMaxRatio = 1.0f;
        std::unique_ptr<HeifDecoder> decoder(sony_heif_create_decoder(dummyFactory));
        HeifFrameInfo frame{};
        CHECK(decoder->init(new MemStream(makeSonyHeader(3)), &frame));
        CHECK(frame.mIccData.size() == sony_heif::displayP3IccProfile().size());
        CHECK(decoder->decode(&frame));
        CHECK(!sony_heif::takePendingGainmapForCurrentThread());
    }

    // 7. Cross-thread Router destruction invalidates pending Gainmap on the decoding thread.
    {
        gNextProbe = HifInfo{640, 2, 10, 2, 1, sony_heif::kPrimariesBt2020, 1, 1, 640, 2};
        gNextGainmap = {1, 2, 3, 4};
        gNextMaxRatio = 5.0f;
        HeifDecoder* rawDecoder = sony_heif_create_decoder(dummyFactory);
        HeifFrameInfo frame{};
        CHECK(rawDecoder->init(new MemStream(makeSonyHeader(4)), &frame));
        CHECK(rawDecoder->decode(&frame));
        // Destroy Router from a different thread (simulating GC / finalizer thread).
        std::thread destroyer([rawDecoder] { delete rawDecoder; });
        destroyer.join();
        CHECK(!sony_heif::takePendingGainmapForCurrentThread());
    }

    // 8. Expiration check rejects stale Gainmap (both decodeMaxAge and tighter initMaxAge).
    {
        auto alive = std::make_shared<std::atomic<bool>>(true);
        auto consumed = std::make_shared<std::atomic<bool>>(false);
        auto payload = std::make_shared<sony_heif::GainmapPayload>(sony_heif::GainmapPayload{{1, 2}, 4.0f});
        int owner = 0;
        sony_heif::registerPendingGainmapForCurrentThread(&owner, alive, consumed, {42, 40}, payload);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        CHECK(!sony_heif::takePendingGainmapForCurrentThread(std::chrono::milliseconds(1)));

        auto encoded = std::make_shared<const std::vector<uint8_t>>(makeSonyHeader(99));
        sony_heif::registerPendingInitForCurrentThread(&owner, alive, consumed, {99, 40}, encoded);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        CHECK(!sony_heif::takePendingGainmapRequestForCurrentThread(
            std::chrono::milliseconds(2000), std::chrono::milliseconds(1)).valid());
    }

    std::puts("Display P3 ICC, SkGainmapInfo ABI, degradation gate, and Router Gainmap lifecycle tests passed");
    return 0;
}
