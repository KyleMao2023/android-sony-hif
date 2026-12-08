#pragma once
#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <vector>

inline uint64_t sonyHeifFastHash64(const uint8_t* data, size_t size) {
    if (!data || size == 0) return 0;
    constexpr uint64_t kP1 = 0x9E3779B185EBCA87ull;
    constexpr uint64_t kP2 = 0xC2B2AE3D27D4EB4Full;
    constexpr uint64_t kP3 = 0x165667B19E3779F9ull;
    constexpr uint64_t kP4 = 0x85EBCA77C2B2AE63ull;
    auto rotl64 = [](uint64_t x, int r) -> uint64_t { return (x << r) | (x >> (64 - r)); };
    auto round = [&](uint64_t acc, uint64_t lane) -> uint64_t {
        acc += lane * kP2;
        acc = rotl64(acc, 31);
        return acc * kP1;
    };
    auto read64 = [](const uint8_t* p) -> uint64_t {
        uint64_t v;
        std::memcpy(&v, p, sizeof(v));
        return v;
    };
    uint64_t h = 0;
    size_t i = 0;
    if (size >= 32) {
        uint64_t v1 = kP1 + kP2, v2 = kP2, v3 = 0, v4 = 0ull - kP1;
        for (; i + 32 <= size; i += 32) {
            v1 = round(v1, read64(data + i));
            v2 = round(v2, read64(data + i + 8));
            v3 = round(v3, read64(data + i + 16));
            v4 = round(v4, read64(data + i + 24));
        }
        h = rotl64(v1, 1) + rotl64(v2, 7) + rotl64(v3, 12) + rotl64(v4, 18);
        auto merge = [&](uint64_t acc, uint64_t v) -> uint64_t {
            acc ^= round(0, v);
            return acc * kP1 + kP4;
        };
        h = merge(h, v1);
        h = merge(h, v2);
        h = merge(h, v3);
        h = merge(h, v4);
    } else {
        h = kP3;
    }
    h += static_cast<uint64_t>(size);
    for (; i + 8 <= size; i += 8) {
        h ^= round(0, read64(data + i));
        h = rotl64(h, 27) * kP1 + kP4;
    }
    for (; i < size; ++i) {
        h ^= static_cast<uint64_t>(data[i]) * kP3;
        h = rotl64(h, 11) * kP1;
    }
    h ^= h >> 33;
    h *= kP2;
    h ^= h >> 29;
    h *= kP3;
    h ^= h >> 32;
    return h ? h : 1ull;
}

using EncodedImage=std::shared_ptr<const std::vector<uint8_t>>;
class SharedDecode final {
public:
    SharedDecode()=default;
    ~SharedDecode();
    void* get()const{return raw_;}
    SharedDecode(const SharedDecode&)=delete;
    SharedDecode& operator=(const SharedDecode&)=delete;
private:
    friend class DecodeQueue;
    void* raw_=nullptr;
    std::function<void()> released_;
};
class DecodeQueue final {
public:
    struct Limits {size_t jobs=8,requests=64,encodedBytes=256u*1024u*1024u;};
    struct Result {
        std::shared_ptr<const SharedDecode> image;
        bool reused=false;
        uint64_t elapsedMs=0;
        std::array<char,192> error{};
    };
    DecodeQueue();
    explicit DecodeQueue(Limits limits);
    ~DecodeQueue();
    DecodeQueue(const DecodeQueue&)=delete;
    DecodeQueue& operator=(const DecodeQueue&)=delete;
    Result acquire(EncodedImage& input,std::chrono::milliseconds timeout,uint64_t precomputedHash=0);
private:
    struct State;
    std::shared_ptr<State>state_;
};
DecodeQueue& processDecodeQueue();
