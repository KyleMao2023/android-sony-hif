#pragma once

#include "gl_shaders.h"
#include "image_store.h"

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <android/native_window.h>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace sony_editor {

enum class SurfaceCapability : int32_t {
    Sdr8Srgb = 0,
    Sdr8P3 = 1,
    Sdr10P3 = 2,
    HdrFp16Scrgb = 3,
    Hdr10BitHlg = 4,
};

struct RenderParams {
    // Crop & geometry
    float cropLeft = 0.0f;
    float cropTop = 0.0f;
    float cropRight = 1.0f;
    float cropBottom = 1.0f;
    int32_t rotQuarter = 0;
    float straightenDeg = 0.0f;
    bool flipH = false;
    bool flipV = false;
    bool bypassCrop = false;

    // Viewport interaction
    float zoom = 1.0f;
    float panX = 0.0f;
    float panY = 0.0f;
    bool bypassEdits = false;
    bool hdrPreviewEnabled = true;
    float displayHdrRatio = 1.0f;

    // Light
    float exposure = 0.0f;
    float brightness = 0.0f;
    float contrast = 0.0f;
    float highlights = 0.0f;
    float shadows = 0.0f;
    float whites = 0.0f;
    float blacks = 0.0f;

    // Color
    float temp = 0.0f;
    float tint = 0.0f;
    float vibrance = 0.0f;
    float saturation = 0.0f;
    float hueShift = 0.0f;
    float hslHue[8] = {};
    float hslSat[8] = {};
    float hslLum[8] = {};

    // Tone Mapping & LUT
    int32_t toneMappingMode = 0; // 0=BT2100_C1, 1=AGX, 2=FILMIC
    float shoulderKnee = 0.35f;
    float hdrHeadroom = 4.0f;
    float lutStrength = 1.0f;
};

struct HistogramResult {
    int32_t r[256] = {};
    int32_t g[256] = {};
    int32_t b[256] = {};
    int32_t luma[256] = {};
    float hdrPercent = 0.0f;
};

struct ExportRequest {
    int32_t maxLongEdge = 0; // 0 = full original resolution
    int32_t colorSpaceMode = 0; // 0 = Display P3, 1 = sRGB
    bool generateGainmap = true;
    RenderParams params{};
};

struct ExportOutput {
    uint32_t outWidth = 0;
    uint32_t outHeight = 0;
    std::vector<uint8_t> rgba8; // top-down RGBA8
    bool hasGainmap = false;
    uint32_t gmWidth = 0;
    uint32_t gmHeight = 0;
    float gmMaxRatio = 1.0f;
    std::vector<uint8_t> gmAlpha8; // top-down ALPHA_8
};

class GlEngine {
public:
    GlEngine() = default;
    ~GlEngine();

    GlEngine(const GlEngine&) = delete;
    GlEngine& operator=(const GlEngine&) = delete;

    // Preview lifecycle (must be called on the dedicated preview GL thread)
    bool attachSurface(ANativeWindow* window, bool requestHdrSurface, std::string& errorOut);
    void resizeSurface(uint32_t width, uint32_t height);
    void detachSurface();
    SurfaceCapability surfaceCapability() const { return capability_; }

    void uploadProxyFromStore(const ImageStore& store);
    void updateCurveLut(const float* rgba256x4);
    void clearCurveLut();
    void update3dLut(uint32_t size, const float* rgbaLut);
    void clear3dLut();
    void updateToneMapLut(const float* lut256);
    void clearToneMapLut();

    bool renderFrame(const ImageStore& store, const RenderParams& params, std::string& errorOut);
    bool computeHistogram(
        const ImageStore& store,
        const RenderParams& params,
        HistogramResult& outHist,
        std::string& errorOut);

    // Self-contained offscreen tiled export (runs on any background thread with its own EGLContext)
    static bool exportImage(
        const ImageStore& store,
        const ExportRequest& req,
        const float* curveRgba256x4,
        const float* toneMapLut256,
        uint32_t lutSize,
        const float* lutRgba,
        const std::function<void(int32_t doneTiles, int32_t totalTiles)>& onProgress,
        ExportOutput& out,
        std::string& errorOut);

private:
    bool initEglDisplay(std::string& errorOut);
    void destroyGlResources();
    void updateRoiIfNeeded(const ImageStore& store, const RenderParams& params);

    EGLDisplay display_ = EGL_NO_DISPLAY;
    EGLConfig config_ = nullptr;
    EGLContext context_ = EGL_NO_CONTEXT;
    EGLSurface surface_ = EGL_NO_SURFACE;
    ANativeWindow* window_ = nullptr;
    uint32_t viewportW_ = 1;
    uint32_t viewportH_ = 1;
    SurfaceCapability capability_ = SurfaceCapability::Sdr8Srgb;

    ShaderProgram shader_;
    GLuint quadVbo_ = 0;
    GLuint quadVao_ = 0;

    GLuint proxyTex_ = 0;
    uint32_t proxyW_ = 0;
    uint32_t proxyH_ = 0;

    GLuint roiTex_ = 0;
    uint32_t roiX_ = 0;
    uint32_t roiY_ = 0;
    uint32_t roiW_ = 0;
    uint32_t roiH_ = 0;
    bool hasRoi_ = false;
    uint32_t roiImgW_ = 0;
    uint32_t roiImgH_ = 0;

    GLuint curveTex_ = 0;
    bool hasCurve_ = false;

    GLuint lutTex_ = 0;
    uint32_t lutSize_ = 0;
    bool hasLut_ = false;

    GLuint toneMapTex_ = 0;
    bool hasToneMapLut_ = false;

    GLuint histFbo_ = 0;
    GLuint histTex_ = 0;
};

} // namespace sony_editor
