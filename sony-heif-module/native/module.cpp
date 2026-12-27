#include <android/api-level.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
#include <android/log.h>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <dlfcn.h>
#include <string>
#include "vendor/zygisk.hpp"
#include "router.h"
#include "gainmap.h"
#include "target_process.h"

namespace {
struct SkData;
struct SkPngChunkReader;
struct SkAndroidCodec;

// Non-trivial move/destructor forces AArch64 Itanium C++ ABI indirect return (x8)
// and indirect by-value parameter passing (x0), matching libhwui.so's sk_sp<SkData>
// and std::unique_ptr<SkAndroidCodec>.
struct SkSpData {
    SkData* ptr = nullptr;
    SkSpData() = default;
    SkSpData(SkSpData&& o) noexcept : ptr(o.ptr) { o.ptr = nullptr; }
    SkSpData(const SkSpData&) = delete;
    SkSpData& operator=(const SkSpData&) = delete;
    ~SkSpData() noexcept {}
};
struct SkUniqueCodec {
    SkAndroidCodec* ptr = nullptr;
    SkUniqueCodec() = default;
    SkUniqueCodec(SkUniqueCodec&& o) noexcept : ptr(o.ptr) { o.ptr = nullptr; }
    SkUniqueCodec(const SkUniqueCodec&) = delete;
    SkUniqueCodec& operator=(const SkUniqueCodec&) = delete;
    ~SkUniqueCodec() noexcept {}
};

using GetGainmapAndroidCodecFn = bool (*)(SkAndroidCodec*, void*, SkAndroidCodec**);
using SkDataMakeWithCopyFn = SkSpData (*)(const void*, size_t);
using SkAndroidCodecMakeFromDataFn = SkUniqueCodec (*)(SkSpData, SkPngChunkReader*);

constexpr const char* kSymGetGainmap =
    "_ZN14SkAndroidCodec22getGainmapAndroidCodecEP13SkGainmapInfoPNSt3__110unique_ptrIS_NS2_14default_deleteIS_EEEE";
constexpr const char* kSymSkDataMakeWithCopy = "_ZN6SkData12MakeWithCopyEPKvm";
constexpr const char* kSymSkAndroidCodecMakeFromData =
    "_ZN14SkAndroidCodec12MakeFromDataE5sk_spI6SkDataEP16SkPngChunkReader";

HeifFactory originalFactory=nullptr;
GetGainmapAndroidCodecFn originalGetGainmap=nullptr;
SkDataMakeWithCopyFn skDataMakeWithCopy=nullptr;
SkAndroidCodecMakeFromDataFn skAndroidCodecMakeFromData=nullptr;

HeifDecoder* hookedFactory(){return sony_heif_create_decoder(originalFactory);}

bool hookedGetGainmapAndroidCodec(SkAndroidCodec* self,void* info,SkAndroidCodec** outCodecPtr){
    if(originalGetGainmap&&originalGetGainmap(self,info,outCodecPtr)){
        return true;
    }
    if(!self||!info||!outCodecPtr||*outCodecPtr!=nullptr){
        return false;
    }
    if(!skDataMakeWithCopy||!skAndroidCodecMakeFromData){
        return false;
    }
    auto req=sony_heif::takePendingGainmapRequestForCurrentThread();
    if(!req.valid()){
        return false;
    }
    if(!sony_heif::validateGainmapInfoFingerprint(info)){
        __android_log_print(ANDROID_LOG_WARN,"SonyHeif",
            "SkGainmapInfo ABI fingerprint mismatch; skipping Gainmap injection");
        return false;
    }
    const char* source="unknown";
    auto payload=sony_heif::resolveGainmapPayload(req,&source);
    if(!payload||payload->imageBytes.empty()||!std::isfinite(payload->maxRatio)||!(payload->maxRatio>1.0f)){
        __android_log_print(ANDROID_LOG_INFO,"SonyHeif",
            "Gainmap not injected (source=%s)",source);
        return false;
    }
    SkSpData data=skDataMakeWithCopy(payload->imageBytes.data(),payload->imageBytes.size());
    if(!data.ptr){
        __android_log_print(ANDROID_LOG_WARN,"SonyHeif","SkData::MakeWithCopy failed for Gainmap");
        return false;
    }
    SkUniqueCodec codec=skAndroidCodecMakeFromData(static_cast<SkSpData&&>(data),nullptr);
    if(!codec.ptr){
        __android_log_print(ANDROID_LOG_WARN,"SonyHeif","SkAndroidCodec::MakeFromData failed for Gainmap");
        return false;
    }
    sony_heif::writeGainmapInfo(info,payload->maxRatio);
    *outCodecPtr=codec.ptr;
    codec.ptr=nullptr;
    __android_log_print(ANDROID_LOG_INFO,"SonyHeif",
        "Injected Gainmap codec (%zu bytes, maxRatio=%.2f, source=%s)",
        payload->imageBytes.size(),payload->maxRatio,source);
    return true;
}

constexpr uint32_t kMaxProcessNameBytes = 512u;
constexpr int kCompanionTimeoutMs = 200;

void setSocketTimeout(int fd,int timeoutMs){
    struct timeval tv{};
    tv.tv_sec=timeoutMs/1000;
    tv.tv_usec=(timeoutMs%1000)*1000;
    (void)setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof(tv));
    (void)setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&tv,sizeof(tv));
}

bool readFully(int fd,void* buf,size_t len){
    uint8_t* dst=static_cast<uint8_t*>(buf);
    size_t done=0;
    while(done<len){
        ssize_t n=recv(fd,dst+done,len-done,0);
        if(n<0){
            if(errno==EINTR)continue;
            return false;
        }
        if(n==0)return false;
        done+=static_cast<size_t>(n);
    }
    return true;
}

bool writeFully(int fd,const void* buf,size_t len){
    const uint8_t* src=static_cast<const uint8_t*>(buf);
    size_t done=0;
    while(done<len){
        ssize_t n=send(fd,src+done,len-done,MSG_NOSIGNAL);
        if(n<0){
            if(errno==EINTR)continue;
            return false;
        }
        if(n==0)return false;
        done+=static_cast<size_t>(n);
    }
    return true;
}

struct CompanionConfigCache {
    pthread_mutex_t mu=PTHREAD_MUTEX_INITIALIZER;
    bool loaded=false;
    bool filePresent=false;
    dev_t dev=0;
    ino_t ino=0;
    off_t size=0;
    long mtimeSec=0;
    long mtimeNsec=0;
    std::string content;
};

CompanionConfigCache gCompanionCache;

// Reply codes over companion socket:
// 0 = config unmatched, 1 = config matched,
// 2 = fallback unmatched (no config), 3 = fallback matched (no config).
uint8_t evaluateTargetInCompanion(const char* name){
    pthread_mutex_lock(&gCompanionCache.mu);
    struct stat st{};
    if(stat(kTargetsConfigPath,&st)!=0||!S_ISREG(st.st_mode)){
        gCompanionCache.loaded=true;
        gCompanionCache.filePresent=false;
        gCompanionCache.content.clear();
        pthread_mutex_unlock(&gCompanionCache.mu);
        return isDefaultTargetProcess(name)?3u:2u;
    }
    const bool unchanged=gCompanionCache.loaded&&gCompanionCache.filePresent&&
        gCompanionCache.dev==st.st_dev&&gCompanionCache.ino==st.st_ino&&
        gCompanionCache.size==st.st_size&&
        gCompanionCache.mtimeSec==static_cast<long>(st.st_mtim.tv_sec)&&
        gCompanionCache.mtimeNsec==static_cast<long>(st.st_mtim.tv_nsec);
    if(!unchanged){
        std::string next;
        bool readOk=false;
        int fd=open(kTargetsConfigPath,O_RDONLY|O_CLOEXEC);
        if(fd>=0){
            readOk=true;
            char chunk[4096];
            while(next.size()<kMaxTargetsConfigBytes){
                const size_t remain=kMaxTargetsConfigBytes-next.size();
                const size_t want=remain<sizeof(chunk)?remain:sizeof(chunk);
                ssize_t n=read(fd,chunk,want);
                if(n<0){
                    if(errno==EINTR)continue;
                    readOk=false;
                    break;
                }
                if(n==0)break;
                next.append(chunk,static_cast<size_t>(n));
            }
            close(fd);
        }
        if(readOk){
            gCompanionCache.loaded=true;
            gCompanionCache.filePresent=true;
            gCompanionCache.dev=st.st_dev;
            gCompanionCache.ino=st.st_ino;
            gCompanionCache.size=st.st_size;
            gCompanionCache.mtimeSec=static_cast<long>(st.st_mtim.tv_sec);
            gCompanionCache.mtimeNsec=static_cast<long>(st.st_mtim.tv_nsec);
            gCompanionCache.content=std::move(next);
        }else{
            pthread_mutex_unlock(&gCompanionCache.mu);
            return isDefaultTargetProcess(name)?3u:2u;
        }
    }
    const bool matched=matchTargetsConfig(name,gCompanionCache.content);
    pthread_mutex_unlock(&gCompanionCache.mu);
    return matched?1u:0u;
}

// Zygisk daemon owns `client` and closes it once this handler returns.
void companionHandler(int client){
    if(client<0)return;
    setSocketTimeout(client,kCompanionTimeoutMs);
    uint32_t nameLen=0;
    if(!readFully(client,&nameLen,sizeof(nameLen))||nameLen==0||nameLen>kMaxProcessNameBytes){
        return;
    }
    char nameBuf[kMaxProcessNameBytes+1];
    if(!readFully(client,nameBuf,nameLen)){
        return;
    }
    nameBuf[nameLen]='\0';
    const uint8_t reply=evaluateTargetInCompanion(nameBuf);
    (void)writeFully(client,&reply,sizeof(reply));
}

class SonyHeifModule final:public zygisk::ModuleBase {
public:
    void onLoad(zygisk::Api* api,JNIEnv* env)override{api_=api;env_=env;}
    void preAppSpecialize(zygisk::AppSpecializeArgs* args)override{
        selected_=false;
        selectSource_="default";
        processName_[0]='\0';
        if(args->nice_name){
            const char* name=env_->GetStringUTFChars(args->nice_name,nullptr);
            if(name){
                const size_t n=std::strlen(name);
                const size_t copyLen=n<(sizeof(processName_)-1)?n:(sizeof(processName_)-1);
                std::memcpy(processName_,name,copyLen);
                processName_[copyLen]='\0';
                if(n>0&&n<=kMaxProcessNameBytes){
                    bool decided=false;
                    int cfd=api_->connectCompanion();
                    if(cfd>=0){
                        setSocketTimeout(cfd,kCompanionTimeoutMs);
                        const uint32_t len32=static_cast<uint32_t>(n);
                        uint8_t reply=0;
                        if(writeFully(cfd,&len32,sizeof(len32))&&
                           writeFully(cfd,name,n)&&
                           readFully(cfd,&reply,sizeof(reply))){
                            decided=true;
                            if(reply==1u){
                                selected_=true;
                                selectSource_="config";
                            }else if(reply==0u){
                                selected_=false;
                                selectSource_="config";
                            }else{
                                selected_=(reply==3u);
                                selectSource_="default-no-config";
                            }
                        }
                        close(cfd);
                    }
                    if(!decided){
                        selected_=isDefaultTargetProcess(name);
                        selectSource_="default-no-companion";
                    }
                }
                env_->ReleaseStringUTFChars(args->nice_name,name);
            }
        }
        if(!selected_)api_->setOption(zygisk::DLCLOSE_MODULE_LIBRARY);
    }
    void postAppSpecialize(const zygisk::AppSpecializeArgs*)override{
        if(!selected_)return;
        struct stat st{};
        if(stat("/system/lib64/libhwui.so",&st)!=0){log("libhwui stat failed");return;}
        originalFactory=reinterpret_cast<HeifFactory>(dlsym(RTLD_DEFAULT,"_Z17createHeifDecoderv"));
        if(!originalFactory){log("original HEIF factory unavailable; leaving platform unchanged");return;}
        void* original=nullptr;
        api_->pltHookRegister(st.st_dev,st.st_ino,"_Z17createHeifDecoderv",reinterpret_cast<void*>(hookedFactory),&original);
        bool ok=api_->pltHookCommit();
        if(original)originalFactory=reinterpret_cast<HeifFactory>(original);
        __android_log_print(ANDROID_LOG_INFO,"SonyHeif",
            "PLT hook commit=%d process=%s source=%s original=%p pid=%d",
            ok,processName_,selectSource_,original,getpid());

        // Optional Android 14+ Gainmap PLT hook: silently degrades to Display P3 SDR on older APIs
        // or devices missing any required libhwui Skia symbol.
        const int apiLevel=android_get_device_api_level();
        sony_heif::GainmapHookSymbols syms{};
        if(apiLevel>=34){
            syms.getGainmapAndroidCodec=dlsym(RTLD_DEFAULT,kSymGetGainmap);
            syms.skDataMakeWithCopy=dlsym(RTLD_DEFAULT,kSymSkDataMakeWithCopy);
            syms.skAndroidCodecMakeFromData=dlsym(RTLD_DEFAULT,kSymSkAndroidCodecMakeFromData);
        }
        if(sony_heif::canInstallGainmapHook(apiLevel,syms)){
            originalGetGainmap=reinterpret_cast<GetGainmapAndroidCodecFn>(syms.getGainmapAndroidCodec);
            skDataMakeWithCopy=reinterpret_cast<SkDataMakeWithCopyFn>(syms.skDataMakeWithCopy);
            skAndroidCodecMakeFromData=reinterpret_cast<SkAndroidCodecMakeFromDataFn>(syms.skAndroidCodecMakeFromData);
            void* origGainmap=nullptr;
            api_->pltHookRegister(st.st_dev,st.st_ino,kSymGetGainmap,
                reinterpret_cast<void*>(hookedGetGainmapAndroidCodec),&origGainmap);
            bool gmOk=api_->pltHookCommit();
            if(origGainmap)originalGetGainmap=reinterpret_cast<GetGainmapAndroidCodecFn>(origGainmap);
            __android_log_print(ANDROID_LOG_INFO,"SonyHeif",
                "Optional Gainmap PLT hook commit=%d process=%s api=%d original=%p pid=%d",
                gmOk,processName_,apiLevel,origGainmap,getpid());
        }else{
            __android_log_print(ANDROID_LOG_INFO,"SonyHeif",
                "Gainmap hook skipped (process=%s api=%d syms=%d/%d/%d); using Display P3 SDR fallback",
                processName_,apiLevel,syms.getGainmapAndroidCodec!=nullptr,
                syms.skDataMakeWithCopy!=nullptr,syms.skAndroidCodecMakeFromData!=nullptr);
        }
        // Never unload this library after attempting a hook: installed pointers must remain valid.
    }
    void preServerSpecialize(zygisk::ServerSpecializeArgs*)override{api_->setOption(zygisk::DLCLOSE_MODULE_LIBRARY);}
private:
    static void log(const char* msg){__android_log_print(ANDROID_LOG_WARN,"SonyHeif","%s",msg);}
    zygisk::Api* api_=nullptr;
    JNIEnv* env_=nullptr;
    bool selected_=false;
    const char* selectSource_="default";
    char processName_[128]={};
};
}
REGISTER_ZYGISK_MODULE(SonyHeifModule)
REGISTER_ZYGISK_COMPANION(companionHandler)
