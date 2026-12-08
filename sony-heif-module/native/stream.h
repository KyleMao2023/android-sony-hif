#pragma once
#include "HeifDecoderAPI.h"
#include <array>
#include <cstring>
#include <memory>

bool isSonyHeifHeader(const uint8_t* data,size_t length);
class ReplayStream final:public HeifStream {
public:
    struct HeaderView {
        const uint8_t* ptr=nullptr;
        size_t len=0;
        const uint8_t* data()const{return ptr;}
        size_t size()const{return len;}
        bool operator==(const std::vector<uint8_t>& other)const{
            return len==other.size()&&(len==0||std::memcmp(ptr,other.data(),len)==0);
        }
    };
    // Probe only the first supported ftyp (8-byte header, then <=128 bytes).
    // Ordinary 24/32-byte boxes stay within the platform's rewind window.
    explicit ReplayStream(HeifStream* source);
    HeaderView header()const{return HeaderView{prefix_.data(),prefixLen_};}
    // Platform consumers must receive their own original object/vtable.
    // Returns null without transferring ownership if the source cannot reset.
    std::unique_ptr<HeifStream> takeOriginalFromStart();
    size_t read(void*,size_t)override;
    bool rewind()override;
    bool seek(size_t)override;
    bool hasLength()const override{return source_->hasLength();}
    size_t getLength()const override{return source_->getLength();}
private:
    std::unique_ptr<HeifStream> source_;
    std::array<uint8_t,128> prefix_{};
    size_t prefixLen_=0,position_=0,sourcePosition_=0;
};
