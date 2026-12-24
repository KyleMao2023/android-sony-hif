#include "router.h"
#include "stream.h"
#include "codec_ffi.h"
#include "decode_queue.h"
#include "gainmap.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <memory>
#include <new>
#ifdef __ANDROID__
#include <android/log.h>
#include <unistd.h>
#define HLOG(...) __android_log_print(ANDROID_LOG_INFO,"SonyHeif",__VA_ARGS__)
#else
#include <cstdio>
#define HLOG(...) std::fprintf(stderr,__VA_ARGS__)
#endif

namespace {
constexpr size_t kMaxInput=128u*1024u*1024u;
class Router final:public HeifDecoder {
public:
    explicit Router(HeifFactory original):originalFactory_(original){}
    ~Router()override{
        if(alive_)alive_->store(false,std::memory_order_release);
        sony_heif::clearPendingGainmapForCurrentThread(this);
        releasePixels();
    }
    bool getEncodedColor(HeifEncodedColor* color)const override{
        return delegated_&&original_?original_->getEncodedColor(color):false;
    }
    bool setOutputColor(HeifColorFormat color)override{
        if(color<kHeifColorFormat_RGB565 || color>kHeifColorFormat_RGBA_1010102)return false;
        format_=color;
        return delegated_&&original_?original_->setOutputColor(color):true;
    }
    bool init(HeifStream* stream,HeifFrameInfo* frame)override{
        sony_heif::clearPendingGainmapForCurrentThread(nullptr);
        gainmap_.reset();cacheKey_={};
        if(gainmapConsumed_)gainmapConsumed_->store(false,std::memory_order_release);
        releasePixels();encoded_.reset();sony_=false;delegated_=false;initialized_=false;row_=0;decoded_=false;
        if(!stream)return false;
        try{
            ReplayStream input(stream);
            if(!isSonyHeifHeader(input.header().data(),input.header().size())){
                delegated_=true;
                if(!original_&&originalFactory_)original_.reset(originalFactory_());
                if(!original_)return false;
                auto platformInput=input.takeOriginalFromStart();
                if(!platformInput){HLOG("platform fallback failed: original stream cannot reset");return false;}
                original_->setOutputColor(format_);
                HLOG("platform fallback using original stream");
                return original_->init(platformInput.release(),frame);
            }
            sony_=true;
            std::vector<uint8_t> encoded;
            size_t expectedLen=0;
            if(input.hasLength()){
                expectedLen=input.getLength();
                if(expectedLen>kMaxInput){HLOG("input exceeds 128 MiB");return false;}
                if(expectedLen>0)encoded.reserve(expectedLen);
            }
            constexpr size_t kLargeChunk=256u*1024u;
            for(;;){
                const size_t pos=encoded.size();
                if(pos>=kMaxInput){
                    uint8_t extra=0;
                    if(input.read(&extra,1)!=0)return false;
                    break;
                }
                const size_t step=expectedLen>pos?expectedLen-pos:(pos>=65536u?kLargeChunk:65536u);
                const size_t want=std::min(step,kMaxInput-pos);
                encoded.resize(pos+want);
                const size_t n=input.read(encoded.data()+pos,want);
                if(n>want)return false;
                encoded.resize(pos+n);
                if(n==0)break;
            }
            if(sony_hif_probe(encoded.data(),encoded.size(),&info_)!=0){HLOG("probe failed: %s",sony_hif_last_error());return false;}
            encoded_=std::make_shared<const std::vector<uint8_t>>(std::move(encoded));
            initialized_=true;
            if(sony_heif::shouldGenerateGainmap(info_)){
                if(!alive_)alive_=std::make_shared<std::atomic<bool>>(true);
                if(!gainmapConsumed_)gainmapConsumed_=std::make_shared<std::atomic<bool>>(false);
                cacheKey_=sony_heif::computeGainmapCacheKey(encoded_);
                sony_heif::registerPendingInitForCurrentThread(this,alive_,gainmapConsumed_,cacheKey_,encoded_);
            }
            fillFrame(frame);
            HLOG("Sony primary %ux%u depth=%u chroma=%u HLG=%u primaries=%u p3=%d grid=%ux%u",info_.width,info_.height,
                info_.bit_depth,info_.chroma,info_.hlg,info_.primaries,sony_heif::usesDisplayP3(info_)?1:0,
                info_.grid_columns,info_.grid_rows);
            return true;
        }catch(...){HLOG("init allocation or stream exception");return false;}
    }
    bool getSequenceInfo(HeifFrameInfo* frame,size_t* count)override{
        return delegated_&&original_?original_->getSequenceInfo(frame,count):false;
    }
    bool decode(HeifFrameInfo* frame)override{
        if(delegated_){
            sony_heif::clearPendingGainmapForCurrentThread(nullptr);
            return original_&&original_->decode(frame);
        }
        if(!sony_||!initialized_)return false;
        row_=0;
        if(!pixels_){
            try{
                auto timeout=std::chrono::milliseconds(15000);
#ifdef __ANDROID__
                // Queuing on the app's main thread must not create a long ANR wait.
                if(gettid()==getpid())timeout=std::chrono::milliseconds(250);
#endif
                auto result=processDecodeQueue().acquire(encoded_,timeout,cacheKey_.hash);
                if(!result.image){HLOG("decode failed: %s (elapsed=%llu ms)",result.error.data(),static_cast<unsigned long long>(result.elapsedMs));return false;}
                pixels_=std::move(result.image);
                HLOG("%s decode %ux%u elapsed=%llu ms",result.reused?"shared":"new",info_.width,info_.height,
                    static_cast<unsigned long long>(result.elapsedMs));
            }catch(...){HLOG("decode queue allocation exception");return false;}
        }
        if(sony_heif::shouldGenerateGainmap(info_)){
            if(!gainmap_&&pixels_){
                const uint8_t* gmData=nullptr;size_t gmLen=0;float gmMaxRatio=1.0f;
                int gmStatus=sony_hif_gainmap(pixels_->get(),&gmData,&gmLen,&gmMaxRatio);
                if(gmStatus==1&&gmData&&gmLen>0&&gmMaxRatio>1.0f){
                    try{
                        auto payload=std::make_shared<sony_heif::GainmapPayload>();
                        payload->imageBytes.assign(gmData,gmData+gmLen);
                        payload->maxRatio=gmMaxRatio;
                        gainmap_=std::move(payload);
                        sony_heif::storeGainmapCache(cacheKey_,gainmap_);
                    }catch(...){gainmap_.reset();}
                }else if(gmStatus==0){
                    sony_heif::storeGainmapCache(cacheKey_,nullptr);
                    HLOG("HLG gainmap omitted (no significant HDR highlights); using Display P3 SDR");
                }
            }
            if(!gainmapConsumed_||!gainmapConsumed_->load(std::memory_order_acquire)){
                if(gainmap_){
                    sony_heif::registerPendingGainmapForCurrentThread(this,alive_,gainmapConsumed_,cacheKey_,gainmap_);
                }else{
                    sony_heif::clearPendingGainmapForCurrentThread(nullptr);
                }
            }
        }else{
            gainmap_.reset();
            sony_heif::clearPendingGainmapForCurrentThread(nullptr);
        }
        decoded_=true;fillFrame(frame);return true;
    }
    bool decodeSequence(int index,HeifFrameInfo* frame)override{
        return delegated_&&original_?original_->decodeSequence(index,frame):false;
    }
    bool getScanline(uint8_t* dst)override{
        if(delegated_)return original_&&original_->getScanline(dst);
        if(!decoded_||!pixels_||!dst||row_>=info_.height)return false;
        if(sony_hif_row(pixels_->get(),row_,static_cast<uint32_t>(format_),dst,rowBytes())!=0)return false;
        ++row_;
        if(gainmap_&&(row_==info_.height||(row_&511u)==0u)){
            sony_heif::touchPendingGainmapForCurrentThread(this);
        }
        if(row_==info_.height)releasePixels();
        return true;
    }
    size_t skipScanlines(size_t count)override{
        if(delegated_)return original_?original_->skipScanlines(count):0;
        if(!decoded_||row_>=info_.height)return 0;
        size_t skipped=std::min(count,size_t(info_.height-row_));row_+=static_cast<uint32_t>(skipped);
        if(gainmap_&&(row_==info_.height||(row_&511u)==0u)){
            sony_heif::touchPendingGainmapForCurrentThread(this);
        }
        if(row_==info_.height)releasePixels();
        return skipped;
    }
    uint32_t getColorDepth()override{
        return delegated_?(original_?original_->getColorDepth():0):(initialized_?info_.bit_depth:0);
    }
private:
    size_t rowBytes()const{return size_t(info_.width)*(format_==kHeifColorFormat_RGB565?2:4);}
    void fillFrame(HeifFrameInfo* frame)const{
        if(!frame)return;
        frame->mWidth=info_.width;frame->mHeight=info_.height;frame->mRotationAngle=0;
        frame->mBytesPerPixel=format_==kHeifColorFormat_RGB565?2:4;frame->mDurationUs=0;
        frame->mBitDepth=info_.bit_depth;
        if(sony_heif::usesDisplayP3(info_)){
            const auto& icc=sony_heif::displayP3IccProfile();
            if(frame->mIccData.size()!=icc.size()||
               std::memcmp(frame->mIccData.data(),icc.data(),icc.size())!=0){
                frame->mIccData.assign(icc.begin(),icc.end());
            }
        }else{
            frame->mIccData.clear();
        }
    }
    void releasePixels(){pixels_.reset();}
    HeifFactory originalFactory_=nullptr;
    std::unique_ptr<HeifDecoder> original_;
    std::shared_ptr<std::atomic<bool>> alive_;
    std::shared_ptr<std::atomic<bool>> gainmapConsumed_;
    sony_heif::GainmapCacheKey cacheKey_{};
    std::shared_ptr<const sony_heif::GainmapPayload> gainmap_;
    EncodedImage encoded_;
    HifInfo info_{};
    std::shared_ptr<const SharedDecode>pixels_;
    HeifColorFormat format_=kHeifColorFormat_RGB565;
    uint32_t row_=0;
    bool sony_=false,delegated_=false,initialized_=false,decoded_=false;
};
}
HeifDecoder* sony_heif_create_decoder(HeifFactory original){
    try{return new(std::nothrow)Router(original);}catch(...){return nullptr;}
}
