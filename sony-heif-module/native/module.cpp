#include <android/api-level.h>
#include <sys/stat.h>
#include <unistd.h>
#include <android/log.h>
#include <cmath>
#include <cstring>
#include <dlfcn.h>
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

class SonyHeifModule final:public zygisk::ModuleBase {
public:
    void onLoad(zygisk::Api* api,JNIEnv* env)override{api_=api;env_=env;}
    void preAppSpecialize(zygisk::AppSpecializeArgs* args)override{
        if(args->nice_name){
            const char* name=env_->GetStringUTFChars(args->nice_name,nullptr);
            if(name){selected_=isTargetProcess(name);
                env_->ReleaseStringUTFChars(args->nice_name,name);}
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
        __android_log_print(ANDROID_LOG_INFO,"SonyHeif","PLT hook commit=%d original=%p pid=%d",ok,original,getpid());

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
                "Optional Gainmap PLT hook commit=%d api=%d original=%p pid=%d",gmOk,apiLevel,origGainmap,getpid());
        }else{
            __android_log_print(ANDROID_LOG_INFO,"SonyHeif",
                "Gainmap hook skipped (api=%d syms=%d/%d/%d); using Display P3 SDR fallback",
                apiLevel,syms.getGainmapAndroidCodec!=nullptr,
                syms.skDataMakeWithCopy!=nullptr,syms.skAndroidCodecMakeFromData!=nullptr);
        }
        // Never unload this library after attempting a hook: installed pointers must remain valid.
    }
    void preServerSpecialize(zygisk::ServerSpecializeArgs*)override{api_->setOption(zygisk::DLCLOSE_MODULE_LIBRARY);}
private:
    static void log(const char* msg){__android_log_print(ANDROID_LOG_WARN,"SonyHeif","%s",msg);}
    zygisk::Api* api_=nullptr;JNIEnv* env_=nullptr;bool selected_=false;
};
}
REGISTER_ZYGISK_MODULE(SonyHeifModule)
