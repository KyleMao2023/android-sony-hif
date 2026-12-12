#include "editor_codec_ffi.h"
#include "gl_engine.h"
#include "image_store.h"

#include <android/bitmap.h>
#include <android/log.h>
#include <android/native_window_jni.h>
#include <jni.h>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "SonyHeifEditor", __VA_ARGS__)

namespace {

using namespace sony_editor;

struct NativeContext {
    ImageStore store;
    GlEngine engine;
    std::mutex glMutex;
};

NativeContext* fromHandle(jlong handle) {
    return reinterpret_cast<NativeContext*>(static_cast<uintptr_t>(handle));
}

void unpackRenderParams(const jfloat* f, const jint* i, RenderParams& p) {
    // float[42]:
    // 0..3: cropL, cropT, cropR, cropB
    // 4: straightenDeg, 5: zoom, 6: panX, 7: panY, 8: displayHdrRatio
    // 9..15: exposure, brightness, contrast, highlights, shadows, whites, blacks
    // 16..20: temp, tint, vibrance, saturation, hueShift
    // 21..28: hslHue[8]
    // 29..36: hslSat[8]
    // 37..44: hslLum[8]
    // 45: shoulderKnee, 46: hdrHeadroom, 47: lutStrength
    p.cropLeft = f[0];
    p.cropTop = f[1];
    p.cropRight = f[2];
    p.cropBottom = f[3];
    p.straightenDeg = f[4];
    p.zoom = f[5];
    p.panX = f[6];
    p.panY = f[7];
    p.displayHdrRatio = f[8];
    p.exposure = f[9];
    p.brightness = f[10];
    p.contrast = f[11];
    p.highlights = f[12];
    p.shadows = f[13];
    p.whites = f[14];
    p.blacks = f[15];
    p.temp = f[16];
    p.tint = f[17];
    p.vibrance = f[18];
    p.saturation = f[19];
    p.hueShift = f[20];
    for (int k = 0; k < 8; ++k) {
        p.hslHue[k] = f[21 + k];
        p.hslSat[k] = f[29 + k];
        p.hslLum[k] = f[37 + k];
    }
    p.shoulderKnee = f[45];
    p.hdrHeadroom = f[46];
    p.lutStrength = f[47];

    // int[7]:
    // 0: rotQuarter, 1: flipH, 2: flipV, 3: bypassCrop, 4: bypassEdits, 5: hdrPreviewEnabled, 6: toneMappingMode
    p.rotQuarter = i[0];
    p.flipH = i[1] != 0;
    p.flipV = i[2] != 0;
    p.bypassCrop = i[3] != 0;
    p.bypassEdits = i[4] != 0;
    p.hdrPreviewEnabled = i[5] != 0;
    p.toneMappingMode = i[6];
}

void throwRuntime(JNIEnv* env, const std::string& msg) {
    jclass cls = env->FindClass("java/lang/RuntimeException");
    if (cls) {
        env->ThrowNew(cls, msg.c_str());
    }
}

} // namespace

extern "C" {

JNIEXPORT jlong JNICALL
Java_com_sonyheif_editor_nativebridge_NativeEditorBridge_nativeCreate(JNIEnv*, jobject) {
    auto* ctx = new NativeContext();
    return static_cast<jlong>(reinterpret_cast<uintptr_t>(ctx));
}

JNIEXPORT void JNICALL
Java_com_sonyheif_editor_nativebridge_NativeEditorBridge_nativeDestroy(JNIEnv*, jobject, jlong handle) {
    auto* ctx = fromHandle(handle);
    if (ctx) {
        std::lock_guard<std::mutex> lock(ctx->glMutex);
        ctx->engine.detachSurface();
        ctx->store.clear();
        delete ctx;
    }
}

JNIEXPORT jboolean JNICALL
Java_com_sonyheif_editor_nativebridge_NativeEditorBridge_nativeIsHeif(JNIEnv* env, jobject, jbyteArray header) {
    if (!header) return JNI_FALSE;
    jsize len = env->GetArrayLength(header);
    std::vector<uint8_t> buf(static_cast<size_t>(len));
    env->GetByteArrayRegion(header, 0, len, reinterpret_cast<jbyte*>(buf.data()));
    return editor_hif_is_heif(buf.data(), buf.size()) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jobject JNICALL
Java_com_sonyheif_editor_nativebridge_NativeEditorBridge_nativeDecodeThumbBitmap(JNIEnv* env, jobject, jbyteArray bytes) {
    if (!bytes) return nullptr;
    jsize len = env->GetArrayLength(bytes);
    jbyte* raw = env->GetByteArrayElements(bytes, nullptr);
    if (!raw) return nullptr;

    uint32_t w = 0, h = 0;
    uint8_t* rgba = nullptr;
    size_t rgbaLen = 0;
    int32_t ok = editor_hif_decode_thumb_rgba8(
        reinterpret_cast<const uint8_t*>(raw),
        static_cast<size_t>(len),
        &w,
        &h,
        &rgba,
        &rgbaLen);
    env->ReleaseByteArrayElements(bytes, raw, JNI_ABORT);

    if (!ok || !rgba || w == 0 || h == 0) {
        if (rgba) editor_hif_free_buf(rgba, rgbaLen);
        return nullptr;
    }

    jclass bmpCls = env->FindClass("android/graphics/Bitmap");
    jclass cfgCls = env->FindClass("android/graphics/Bitmap$Config");
    jfieldID argbField = env->GetStaticFieldID(cfgCls, "ARGB_8888", "Landroid/graphics/Bitmap$Config;");
    jobject argbCfg = env->GetStaticObjectField(cfgCls, argbField);
    jmethodID createMeth = env->GetStaticMethodID(
        bmpCls,
        "createBitmap",
        "(IILandroid/graphics/Bitmap$Config;)Landroid/graphics/Bitmap;");
    jobject bmp = env->CallStaticObjectMethod(
        bmpCls,
        createMeth,
        static_cast<jint>(w),
        static_cast<jint>(h),
        argbCfg);
    if (bmp) {
        void* dst = nullptr;
        if (AndroidBitmap_lockPixels(env, bmp, &dst) == ANDROID_BITMAP_RESULT_SUCCESS && dst) {
            std::memcpy(dst, rgba, std::min<size_t>(rgbaLen, static_cast<size_t>(w) * h * 4u));
            AndroidBitmap_unlockPixels(env, bmp);
        }
    }
    editor_hif_free_buf(rgba, rgbaLen);
    return bmp;
}

JNIEXPORT jintArray JNICALL
Java_com_sonyheif_editor_nativebridge_NativeEditorBridge_nativeLoadHif(JNIEnv* env, jobject, jlong handle, jbyteArray bytes) {
    auto* ctx = fromHandle(handle);
    if (!ctx || !bytes) {
        throwRuntime(env, "invalid native handle or HIF bytes");
        return nullptr;
    }
    jsize len = env->GetArrayLength(bytes);
    jbyte* raw = env->GetByteArrayElements(bytes, nullptr);
    if (!raw) {
        throwRuntime(env, "OOM reading HIF byte array");
        return nullptr;
    }

    std::string err;
    bool ok = ctx->store.loadHif(reinterpret_cast<const uint8_t*>(raw), static_cast<size_t>(len), err);
    env->ReleaseByteArrayElements(bytes, raw, JNI_ABORT);
    if (!ok) {
        throwRuntime(env, err);
        return nullptr;
    }

    {
        std::lock_guard<std::mutex> lock(ctx->glMutex);
        ctx->engine.uploadProxyFromStore(ctx->store);
    }

    ActiveImageMetadata m = ctx->store.metadata();
    jint vals[10] = {
        static_cast<jint>(m.width),
        static_cast<jint>(m.height),
        static_cast<jint>(m.bitDepth),
        static_cast<jint>(m.chroma),
        static_cast<jint>(m.primaries),
        static_cast<jint>(m.transfer),
        m.isHlg ? 1 : 0,
        m.isHdr ? 1 : 0,
        m.isHeif ? 1 : 0,
        m.hasExif ? 1 : 0,
    };
    jintArray arr = env->NewIntArray(10);
    env->SetIntArrayRegion(arr, 0, 10, vals);
    return arr;
}

JNIEXPORT jintArray JNICALL
Java_com_sonyheif_editor_nativebridge_NativeEditorBridge_nativeLoadBitmap(
    JNIEnv* env,
    jobject,
    jlong handle,
    jobject bitmap,
    jint colorSpaceCode,
    jobject gainmapBitmap,
    jfloatArray gainmapScalars) {
    auto* ctx = fromHandle(handle);
    if (!ctx || !bitmap) {
        throwRuntime(env, "invalid bitmap input");
        return nullptr;
    }
    AndroidBitmapInfo info{};
    if (AndroidBitmap_getInfo(env, bitmap, &info) != ANDROID_BITMAP_RESULT_SUCCESS ||
        info.format != ANDROID_BITMAP_FORMAT_RGBA_8888) {
        throwRuntime(env, "bitmap must be RGBA_8888");
        return nullptr;
    }
    void* px = nullptr;
    if (AndroidBitmap_lockPixels(env, bitmap, &px) != ANDROID_BITMAP_RESULT_SUCCESS || !px) {
        throwRuntime(env, "failed to lock bitmap pixels");
        return nullptr;
    }

    // Copy tightly row-by-row in case stride != width*4
    size_t rowBytes = static_cast<size_t>(info.width) * 4u;
    std::vector<uint8_t> tightRgba(rowBytes * info.height);
    const auto* srcBytes = static_cast<const uint8_t*>(px);
    for (uint32_t y = 0; y < info.height; ++y) {
        std::memcpy(tightRgba.data() + y * rowBytes, srcBytes + y * info.stride, rowBytes);
    }
    AndroidBitmap_unlockPixels(env, bitmap);

    GainmapParams gm{};
    if (gainmapBitmap && gainmapScalars) {
        AndroidBitmapInfo gmInfo{};
        void* gmPx = nullptr;
        if (AndroidBitmap_getInfo(env, gainmapBitmap, &gmInfo) == ANDROID_BITMAP_RESULT_SUCCESS &&
            (gmInfo.format == ANDROID_BITMAP_FORMAT_A_8 || gmInfo.format == ANDROID_BITMAP_FORMAT_RGBA_8888) &&
            AndroidBitmap_lockPixels(env, gainmapBitmap, &gmPx) == ANDROID_BITMAP_RESULT_SUCCESS &&
            gmPx) {
            gm.present = true;
            gm.width = gmInfo.width;
            gm.height = gmInfo.height;
            gm.channels = (gmInfo.format == ANDROID_BITMAP_FORMAT_A_8) ? 1u : 4u;
            size_t gmRow = static_cast<size_t>(gmInfo.width) * gm.channels;
            gm.pixels.resize(gmRow * gmInfo.height);
            const auto* gmSrc = static_cast<const uint8_t*>(gmPx);
            for (uint32_t y = 0; y < gmInfo.height; ++y) {
                std::memcpy(gm.pixels.data() + y * gmRow, gmSrc + y * gmInfo.stride, gmRow);
            }
            AndroidBitmap_unlockPixels(env, gainmapBitmap);

            jfloat scalars[16] = {};
            jsize slen = std::min<jsize>(16, env->GetArrayLength(gainmapScalars));
            env->GetFloatArrayRegion(gainmapScalars, 0, slen, scalars);
            for (int c = 0; c < 3; ++c) {
                gm.ratioMin[c] = scalars[c];
                gm.ratioMax[c] = scalars[3 + c];
                gm.gamma[c] = scalars[6 + c];
                gm.epsilonSdr[c] = scalars[9 + c];
                gm.epsilonHdr[c] = scalars[12 + c];
            }
            gm.displayRatioFullHdr = scalars[15];
        }
    }

    std::string err;
    if (!ctx->store.loadBitmap(
            info.width,
            info.height,
            tightRgba.data(),
            tightRgba.size(),
            static_cast<uint32_t>(colorSpaceCode),
            gm,
            err)) {
        throwRuntime(env, err);
        return nullptr;
    }

    {
        std::lock_guard<std::mutex> lock(ctx->glMutex);
        ctx->engine.uploadProxyFromStore(ctx->store);
    }

    ActiveImageMetadata m = ctx->store.metadata();
    jint vals[10] = {
        static_cast<jint>(m.width),
        static_cast<jint>(m.height),
        static_cast<jint>(m.bitDepth),
        static_cast<jint>(m.chroma),
        static_cast<jint>(m.primaries),
        static_cast<jint>(m.transfer),
        0,
        m.isHdr ? 1 : 0,
        0,
        0,
    };
    jintArray arr = env->NewIntArray(10);
    env->SetIntArrayRegion(arr, 0, 10, vals);
    return arr;
}

JNIEXPORT jbyteArray JNICALL
Java_com_sonyheif_editor_nativebridge_NativeEditorBridge_nativeGetExifTiff(JNIEnv* env, jobject, jlong handle) {
    auto* ctx = fromHandle(handle);
    if (!ctx) return nullptr;
    std::vector<uint8_t> exif = ctx->store.copyExifTiff();
    if (exif.empty()) return nullptr;
    jbyteArray arr = env->NewByteArray(static_cast<jsize>(exif.size()));
    env->SetByteArrayRegion(arr, 0, static_cast<jsize>(exif.size()), reinterpret_cast<const jbyte*>(exif.data()));
    return arr;
}

JNIEXPORT jint JNICALL
Java_com_sonyheif_editor_nativebridge_NativeEditorBridge_nativeAttachSurface(JNIEnv* env, jobject, jlong handle, jobject surface, jboolean requestHdrSurface) {
    auto* ctx = fromHandle(handle);
    if (!ctx || !surface) return -1;
    ANativeWindow* win = ANativeWindow_fromSurface(env, surface);
    if (!win) return -1;

    std::lock_guard<std::mutex> lock(ctx->glMutex);
    std::string err;
    bool ok = ctx->engine.attachSurface(win, requestHdrSurface == JNI_TRUE, err);
    ANativeWindow_release(win);
    if (!ok) {
        LOGE("attachSurface failed: %s", err.c_str());
        return -1;
    }
    if (ctx->store.hasImage()) {
        ctx->engine.uploadProxyFromStore(ctx->store);
    }
    return static_cast<jint>(ctx->engine.surfaceCapability());
}

JNIEXPORT void JNICALL
Java_com_sonyheif_editor_nativebridge_NativeEditorBridge_nativeResizeSurface(JNIEnv*, jobject, jlong handle, jint width, jint height) {
    auto* ctx = fromHandle(handle);
    if (!ctx) return;
    std::lock_guard<std::mutex> lock(ctx->glMutex);
    ctx->engine.resizeSurface(static_cast<uint32_t>(width), static_cast<uint32_t>(height));
}

JNIEXPORT void JNICALL
Java_com_sonyheif_editor_nativebridge_NativeEditorBridge_nativeDetachSurface(JNIEnv*, jobject, jlong handle) {
    auto* ctx = fromHandle(handle);
    if (!ctx) return;
    std::lock_guard<std::mutex> lock(ctx->glMutex);
    ctx->engine.detachSurface();
}

JNIEXPORT void JNICALL
Java_com_sonyheif_editor_nativebridge_NativeEditorBridge_nativeUploadProxy(JNIEnv*, jobject, jlong handle) {
    auto* ctx = fromHandle(handle);
    if (!ctx) return;
    std::lock_guard<std::mutex> lock(ctx->glMutex);
    if (ctx->store.hasImage()) {
        ctx->engine.uploadProxyFromStore(ctx->store);
    }
}

JNIEXPORT void JNICALL
Java_com_sonyheif_editor_nativebridge_NativeEditorBridge_nativeUpdateCurveLut(JNIEnv* env, jobject, jlong handle, jfloatArray rgba256x4) {
    auto* ctx = fromHandle(handle);
    if (!ctx) return;
    std::lock_guard<std::mutex> lock(ctx->glMutex);
    if (!rgba256x4) {
        ctx->engine.clearCurveLut();
        return;
    }
    if (env->GetArrayLength(rgba256x4) < 1024) return;
    jfloat buf[1024];
    env->GetFloatArrayRegion(rgba256x4, 0, 1024, buf);
    ctx->engine.updateCurveLut(buf);
}

JNIEXPORT void JNICALL
Java_com_sonyheif_editor_nativebridge_NativeEditorBridge_nativeUpdate3dLut(JNIEnv* env, jobject, jlong handle, jint size, jfloatArray rgbaLut) {
    auto* ctx = fromHandle(handle);
    if (!ctx) return;
    std::lock_guard<std::mutex> lock(ctx->glMutex);
    if (!rgbaLut || size < 2) {
        ctx->engine.clear3dLut();
        return;
    }
    jsize len = env->GetArrayLength(rgbaLut);
    std::vector<float> vec(static_cast<size_t>(len));
    env->GetFloatArrayRegion(rgbaLut, 0, len, vec.data());
    ctx->engine.update3dLut(static_cast<uint32_t>(size), vec.data());
}

JNIEXPORT void JNICALL
Java_com_sonyheif_editor_nativebridge_NativeEditorBridge_nativeUpdateToneMapLut(JNIEnv* env, jobject, jlong handle, jfloatArray lut256) {
    auto* ctx = fromHandle(handle);
    if (!ctx) return;
    std::lock_guard<std::mutex> lock(ctx->glMutex);
    if (!lut256 || env->GetArrayLength(lut256) < 256) {
        ctx->engine.clearToneMapLut();
        return;
    }
    jfloat buf[256];
    env->GetFloatArrayRegion(lut256, 0, 256, buf);
    ctx->engine.updateToneMapLut(buf);
}

JNIEXPORT jboolean JNICALL
Java_com_sonyheif_editor_nativebridge_NativeEditorBridge_nativeRenderFrame(
    JNIEnv* env,
    jobject,
    jlong handle,
    jfloatArray floats,
    jintArray ints) {
    auto* ctx = fromHandle(handle);
    if (!ctx || !floats || !ints) return JNI_FALSE;
    jfloat f[48] = {};
    jint i[7] = {};
    env->GetFloatArrayRegion(floats, 0, 48, f);
    env->GetIntArrayRegion(ints, 0, 7, i);
    RenderParams p{};
    unpackRenderParams(f, i, p);

    std::lock_guard<std::mutex> lock(ctx->glMutex);
    std::string err;
    return ctx->engine.renderFrame(ctx->store, p, err) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jintArray JNICALL
Java_com_sonyheif_editor_nativebridge_NativeEditorBridge_nativeComputeHistogram(
    JNIEnv* env,
    jobject,
    jlong handle,
    jfloatArray floats,
    jintArray ints) {
    auto* ctx = fromHandle(handle);
    if (!ctx || !floats || !ints) return nullptr;
    jfloat f[48] = {};
    jint i[7] = {};
    env->GetFloatArrayRegion(floats, 0, 48, f);
    env->GetIntArrayRegion(ints, 0, 7, i);
    RenderParams p{};
    unpackRenderParams(f, i, p);

    HistogramResult hist{};
    std::string err;
    {
        std::lock_guard<std::mutex> lock(ctx->glMutex);
        if (!ctx->engine.computeHistogram(ctx->store, p, hist, err)) {
            return nullptr;
        }
    }

    // Return 1025 ints: R[256], G[256], B[256], Luma[256], hdrPercentX100
    jintArray arr = env->NewIntArray(1025);
    env->SetIntArrayRegion(arr, 0, 256, hist.r);
    env->SetIntArrayRegion(arr, 256, 256, hist.g);
    env->SetIntArrayRegion(arr, 512, 256, hist.b);
    env->SetIntArrayRegion(arr, 768, 256, hist.luma);
    jint hdrTenths = static_cast<jint>(hist.hdrPercent * 100.0f);
    env->SetIntArrayRegion(arr, 1024, 1, &hdrTenths);
    return arr;
}

JNIEXPORT jobject JNICALL
Java_com_sonyheif_editor_nativebridge_NativeEditorBridge_nativeExport(
    JNIEnv* env,
    jobject,
    jlong handle,
    jfloatArray floats,
    jintArray ints,
    jfloatArray curveRgba256x4,
    jfloatArray toneMapLut256,
    jint lutSize,
    jfloatArray lutRgba,
    jint maxLongEdge,
    jint colorSpaceMode,
    jboolean generateGainmap,
    jobject progressCallback) {
    auto* ctx = fromHandle(handle);
    if (!ctx || !floats || !ints) {
        throwRuntime(env, "invalid export arguments");
        return nullptr;
    }

    jfloat f[48] = {};
    jint i[7] = {};
    env->GetFloatArrayRegion(floats, 0, 48, f);
    env->GetIntArrayRegion(ints, 0, 7, i);

    ExportRequest req{};
    req.maxLongEdge = maxLongEdge;
    req.colorSpaceMode = colorSpaceMode;
    req.generateGainmap = (generateGainmap == JNI_TRUE);
    unpackRenderParams(f, i, req.params);

    std::vector<float> curveVec;
    if (curveRgba256x4 && env->GetArrayLength(curveRgba256x4) >= 1024) {
        curveVec.resize(1024);
        env->GetFloatArrayRegion(curveRgba256x4, 0, 1024, curveVec.data());
    }
    std::vector<float> toneMapVec;
    if (toneMapLut256 && env->GetArrayLength(toneMapLut256) >= 256) {
        toneMapVec.resize(256);
        env->GetFloatArrayRegion(toneMapLut256, 0, 256, toneMapVec.data());
    }
    std::vector<float> lutVec;
    if (lutRgba && lutSize >= 2) {
        jsize len = env->GetArrayLength(lutRgba);
        lutVec.resize(static_cast<size_t>(len));
        env->GetFloatArrayRegion(lutRgba, 0, len, lutVec.data());
    }

    jmethodID onProgMeth = nullptr;
    if (progressCallback) {
        jclass cbCls = env->GetObjectClass(progressCallback);
        onProgMeth = env->GetMethodID(cbCls, "onProgress", "(II)V");
    }

    ExportOutput out{};
    std::string err;
    bool ok = GlEngine::exportImage(
        ctx->store,
        req,
        curveVec.empty() ? nullptr : curveVec.data(),
        toneMapVec.empty() ? nullptr : toneMapVec.data(),
        static_cast<uint32_t>(lutSize),
        lutVec.empty() ? nullptr : lutVec.data(),
        [&](int32_t done, int32_t total) {
            if (progressCallback && onProgMeth) {
                env->CallVoidMethod(progressCallback, onProgMeth, done, total);
            }
        },
        out,
        err);
    if (!ok) {
        throwRuntime(env, err);
        return nullptr;
    }

    // Create base Bitmap (ARGB_8888, Display P3 or sRGB)
    jclass bmpCls = env->FindClass("android/graphics/Bitmap");
    jclass cfgCls = env->FindClass("android/graphics/Bitmap$Config");
    jfieldID argbField = env->GetStaticFieldID(cfgCls, "ARGB_8888", "Landroid/graphics/Bitmap$Config;");
    jobject argbCfg = env->GetStaticObjectField(cfgCls, argbField);
    jclass csCls = env->FindClass("android/graphics/ColorSpace");
    jclass csNamedCls = env->FindClass("android/graphics/ColorSpace$Named");
    jfieldID csNameField = env->GetStaticFieldID(
        csNamedCls,
        (colorSpaceMode == 1) ? "SRGB" : "DISPLAY_P3",
        "Landroid/graphics/ColorSpace$Named;");
    jobject csNamed = env->GetStaticObjectField(csNamedCls, csNameField);
    jmethodID csGetMeth = env->GetStaticMethodID(csCls, "get", "(Landroid/graphics/ColorSpace$Named;)Landroid/graphics/ColorSpace;");
    jobject csObj = env->CallStaticObjectMethod(csCls, csGetMeth, csNamed);

    jmethodID createWithCs = env->GetStaticMethodID(
        bmpCls,
        "createBitmap",
        "(IILandroid/graphics/Bitmap$Config;ZLandroid/graphics/ColorSpace;)Landroid/graphics/Bitmap;");
    jobject baseBmp = env->CallStaticObjectMethod(
        bmpCls,
        createWithCs,
        static_cast<jint>(out.outWidth),
        static_cast<jint>(out.outHeight),
        argbCfg,
        JNI_FALSE,
        csObj);
    if (!baseBmp) {
        throwRuntime(env, "failed to allocate export Bitmap");
        return nullptr;
    }
    void* baseDst = nullptr;
    if (AndroidBitmap_lockPixels(env, baseBmp, &baseDst) != ANDROID_BITMAP_RESULT_SUCCESS || !baseDst) {
        throwRuntime(env, "failed to lock export Bitmap");
        return nullptr;
    }
    AndroidBitmapInfo baseInfo{};
    AndroidBitmap_getInfo(env, baseBmp, &baseInfo);
    auto* dstBytes = static_cast<uint8_t*>(baseDst);
    size_t rowBytes = static_cast<size_t>(out.outWidth) * 4u;
    for (uint32_t y = 0; y < out.outHeight; ++y) {
        std::memcpy(dstBytes + y * baseInfo.stride, out.rgba8.data() + y * rowBytes, rowBytes);
    }
    AndroidBitmap_unlockPixels(env, baseBmp);
    out.rgba8.clear();
    out.rgba8.shrink_to_fit();

    jobject gmBmp = nullptr;
    if (out.hasGainmap && out.gmWidth > 0 && out.gmHeight > 0 && !out.gmAlpha8.empty()) {
        jfieldID a8Field = env->GetStaticFieldID(cfgCls, "ALPHA_8", "Landroid/graphics/Bitmap$Config;");
        jobject a8Cfg = env->GetStaticObjectField(cfgCls, a8Field);
        jmethodID createSimple = env->GetStaticMethodID(
            bmpCls,
            "createBitmap",
            "(IILandroid/graphics/Bitmap$Config;)Landroid/graphics/Bitmap;");
        gmBmp = env->CallStaticObjectMethod(
            bmpCls,
            createSimple,
            static_cast<jint>(out.gmWidth),
            static_cast<jint>(out.gmHeight),
            a8Cfg);
        if (gmBmp) {
            void* gmDst = nullptr;
            if (AndroidBitmap_lockPixels(env, gmBmp, &gmDst) == ANDROID_BITMAP_RESULT_SUCCESS && gmDst) {
                AndroidBitmapInfo gmInfo{};
                AndroidBitmap_getInfo(env, gmBmp, &gmInfo);
                auto* gmDstBytes = static_cast<uint8_t*>(gmDst);
                for (uint32_t y = 0; y < out.gmHeight; ++y) {
                    std::memcpy(gmDstBytes + y * gmInfo.stride, out.gmAlpha8.data() + static_cast<size_t>(y) * out.gmWidth, out.gmWidth);
                }
                AndroidBitmap_unlockPixels(env, gmBmp);
            }
        }
    }

    jclass bundleCls = env->FindClass("com/sonyheif/editor/nativebridge/NativeExportBundle");
    jmethodID ctor = env->GetMethodID(
        bundleCls,
        "<init>",
        "(Landroid/graphics/Bitmap;Landroid/graphics/Bitmap;F)V");
    return env->NewObject(bundleCls, ctor, baseBmp, gmBmp, out.gmMaxRatio);
}

} // extern "C"
