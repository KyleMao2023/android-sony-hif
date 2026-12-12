#include "gl_engine.h"

#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace sony_editor {

#ifndef EGL_COLOR_COMPONENT_TYPE_EXT
#define EGL_COLOR_COMPONENT_TYPE_EXT 0x3339
#endif
#ifndef EGL_COLOR_COMPONENT_TYPE_FLOAT_EXT
#define EGL_COLOR_COMPONENT_TYPE_FLOAT_EXT 0x333B
#endif
#ifndef EGL_GL_COLORSPACE_KHR
#define EGL_GL_COLORSPACE_KHR 0x309D
#endif
#ifndef EGL_GL_COLORSPACE_SCRGB_LINEAR_EXT
#define EGL_GL_COLORSPACE_SCRGB_LINEAR_EXT 0x3350
#endif
#ifndef EGL_GL_COLORSPACE_DISPLAY_P3_PASSTHROUGH_EXT
#define EGL_GL_COLORSPACE_DISPLAY_P3_PASSTHROUGH_EXT 0x3490
#endif
#ifndef EGL_GL_COLORSPACE_DISPLAY_P3_EXT
#define EGL_GL_COLORSPACE_DISPLAY_P3_EXT 0x3363
#endif
#ifndef EGL_GL_COLORSPACE_BT2020_HLG_EXT
#define EGL_GL_COLORSPACE_BT2020_HLG_EXT 0x3540
#endif
#ifndef EGL_OPENGL_ES3_BIT_KHR
#define EGL_OPENGL_ES3_BIT_KHR 0x0040
#endif

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr uint32_t kHistW = 240;
constexpr uint32_t kHistH = 160;
constexpr uint32_t kTileSize = 1024;
constexpr uint32_t kMaxRoiDim = 1536;

bool hasExt(const char* exts, const char* name) {
    if (!exts || !name) return false;
    return std::strstr(exts, name) != nullptr;
}

void createQuad(GLuint& vao, GLuint& vbo) {
    static const float kQuad[8] = {
        -1.0f, -1.0f,
         1.0f, -1.0f,
        -1.0f,  1.0f,
         1.0f,  1.0f,
    };
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kQuad), kQuad, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glBindVertexArray(0);
}

void upload2dRgba16f(GLuint& tex, uint32_t w, uint32_t h, const uint16_t* data) {
    if (tex == 0) {
        glGenTextures(1, &tex);
    }
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, static_cast<GLsizei>(w), static_cast<GLsizei>(h), 0, GL_RGBA, GL_HALF_FLOAT, data);
    glBindTexture(GL_TEXTURE_2D, 0);
}

void uploadCurve2dRgba16f(GLuint& tex, const float* rgba256x4) {
    std::vector<uint16_t> halfs(256u * 4u);
    for (size_t i = 0; i < halfs.size(); ++i) {
        halfs[i] = floatToHalf(rgba256x4[i]);
    }
    upload2dRgba16f(tex, 256, 1, halfs.data());
}

void uploadLut3dRgba16f(GLuint& tex, uint32_t size, const float* rgbaLut) {
    size_t count = static_cast<size_t>(size) * size * size * 4u;
    std::vector<uint16_t> halfs(count);
    for (size_t i = 0; i < count; ++i) {
        halfs[i] = floatToHalf(rgbaLut[i]);
    }
    if (tex == 0) {
        glGenTextures(1, &tex);
    }
    glBindTexture(GL_TEXTURE_3D, tex);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage3D(
        GL_TEXTURE_3D,
        0,
        GL_RGBA16F,
        static_cast<GLsizei>(size),
        static_cast<GLsizei>(size),
        static_cast<GLsizei>(size),
        0,
        GL_RGBA,
        GL_HALF_FLOAT,
        halfs.data());
    glBindTexture(GL_TEXTURE_3D, 0);
}

void bindParamsUniforms(
    const ShaderProgram& s,
    const RenderParams& p,
    float srcAspect,
    float viewportAspect,
    int32_t outputMode,
    int32_t flipY,
    bool isTileExport,
    const float tileUvRect[4],
    bool hasRoi,
    const float roiUvRect[4],
    bool hasCurve,
    bool hasLut,
    uint32_t lutSize,
    bool hasToneMapLut,
    bool isHdrSource,
    float gainmapMaxRatio) {
    glUniform4f(s.uCropRect, p.cropLeft, p.cropTop, p.cropRight, p.cropBottom);
    glUniform1i(s.uRotQuarter, p.rotQuarter);
    glUniform1f(s.uStraightenRad, p.straightenDeg * (kPi / 180.0f));
    glUniform2f(s.uFlip, p.flipH ? 1.0f : 0.0f, p.flipV ? 1.0f : 0.0f);
    glUniform1f(s.uViewportAspect, viewportAspect);
    glUniform1f(s.uSrcAspect, srcAspect);
    glUniform1f(s.uZoom, p.zoom);
    glUniform2f(s.uPan, p.panX, p.panY);
    glUniform1i(s.uBypassCrop, p.bypassCrop ? 1 : 0);
    glUniform1i(s.uIsTileExport, isTileExport ? 1 : 0);
    if (tileUvRect) {
        glUniform4f(s.uTileUvRect, tileUvRect[0], tileUvRect[1], tileUvRect[2], tileUvRect[3]);
    } else {
        glUniform4f(s.uTileUvRect, 0.0f, 0.0f, 1.0f, 1.0f);
    }
    glUniform1i(s.uFlipY, flipY);

    glUniform1i(s.uHasRoi, hasRoi ? 1 : 0);
    if (roiUvRect) {
        glUniform4f(s.uRoiUvRect, roiUvRect[0], roiUvRect[1], roiUvRect[2], roiUvRect[3]);
    } else {
        glUniform4f(s.uRoiUvRect, 0.0f, 0.0f, 1.0f, 1.0f);
    }
    glUniform1i(s.uHasCurve, hasCurve ? 1 : 0);
    glUniform1i(s.uHasLut, hasLut ? 1 : 0);
    glUniform1f(s.uLutStrength, p.lutStrength);
    glUniform1f(s.uLutSize, static_cast<float>(std::max<uint32_t>(2, lutSize)));
    glUniform1i(s.uHasToneMapLut, hasToneMapLut ? 1 : 0);

    glUniform1f(s.uExposure, p.exposure);
    glUniform1f(s.uBrightness, p.brightness);
    glUniform1f(s.uContrast, p.contrast);
    glUniform1f(s.uHighlights, p.highlights);
    glUniform1f(s.uShadows, p.shadows);
    glUniform1f(s.uWhites, p.whites);
    glUniform1f(s.uBlacks, p.blacks);

    glUniform1f(s.uTemp, p.temp);
    glUniform1f(s.uTint, p.tint);
    glUniform1f(s.uVibrance, p.vibrance);
    glUniform1f(s.uSaturation, p.saturation);
    glUniform1f(s.uHueShift, p.hueShift);
    glUniform1fv(s.uHslHue, 8, p.hslHue);
    glUniform1fv(s.uHslSat, 8, p.hslSat);
    glUniform1fv(s.uHslLum, 8, p.hslLum);

    glUniform1i(s.uToneMappingMode, p.toneMappingMode);
    glUniform1f(s.uShoulderKnee, p.shoulderKnee);
    glUniform1f(s.uHdrHeadroom, p.hdrHeadroom);
    glUniform1f(s.uDisplayHdrRatio, p.displayHdrRatio);
    glUniform1i(s.uOutputMode, outputMode);
    glUniform1i(s.uBypassEdits, p.bypassEdits ? 1 : 0);
    glUniform1i(s.uIsHdrSource, isHdrSource ? 1 : 0);
    glUniform1f(s.uGainmapMaxRatio, gainmapMaxRatio);
}

// CPU mirror of shader inverse geometry for exact ROI/tile source rectangle computation.
void mapOutputQToSourceUv(
    float qx,
    float qy,
    const RenderParams& p,
    float srcAspect,
    float& outU,
    float& outV) {
    float rotAspect = ((p.rotQuarter & 1) != 0) ? (1.0f / std::max(srcAspect, 1e-4f)) : srcAspect;
    float cL = p.bypassCrop ? 0.0f : p.cropLeft;
    float cT = p.bypassCrop ? 0.0f : p.cropTop;
    float cR = p.bypassCrop ? 1.0f : p.cropRight;
    float cB = p.bypassCrop ? 1.0f : p.cropBottom;

    float rx = cL + (cR - cL) * qx;
    float ry = cT + (cB - cT) * qy;

    float rad = p.straightenDeg * (kPi / 180.0f);
    if (std::abs(rad) > 1e-5f) {
        float cx = 0.5f * (cL + cR);
        float cy = 0.5f * (cT + cB);
        float dx = (rx - cx) * rotAspect;
        float dy = ry - cy;
        float cs = std::cos(rad);
        float sn = std::sin(rad);
        float drx = dx * cs + dy * sn;
        float dry = -dx * sn + dy * cs;
        rx = drx / rotAspect + cx;
        ry = dry + cy;
    }

    if (p.flipH) rx = 1.0f - rx;
    if (p.flipV) ry = 1.0f - ry;
    int q = ((p.rotQuarter % 4) + 4) % 4;
    if (q == 1) {
        outU = ry;
        outV = 1.0f - rx;
    } else if (q == 2) {
        outU = 1.0f - rx;
        outV = 1.0f - ry;
    } else if (q == 3) {
        outU = 1.0f - ry;
        outV = rx;
    } else {
        outU = rx;
        outV = ry;
    }
}

} // namespace

GlEngine::~GlEngine() {
    detachSurface();
}

bool GlEngine::initEglDisplay(std::string& errorOut) {
    if (display_ != EGL_NO_DISPLAY) {
        return true;
    }
    display_ = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (display_ == EGL_NO_DISPLAY) {
        errorOut = "eglGetDisplay failed";
        return false;
    }
    EGLint maj = 0;
    EGLint min = 0;
    if (!eglInitialize(display_, &maj, &min)) {
        display_ = EGL_NO_DISPLAY;
        errorOut = "eglInitialize failed";
        return false;
    }
    return true;
}

void GlEngine::destroyGlResources() {
    if (histFbo_ != 0) {
        glDeleteFramebuffers(1, &histFbo_);
        histFbo_ = 0;
    }
    if (histTex_ != 0) {
        glDeleteTextures(1, &histTex_);
        histTex_ = 0;
    }
    if (proxyTex_ != 0) {
        glDeleteTextures(1, &proxyTex_);
        proxyTex_ = 0;
    }
    if (roiTex_ != 0) {
        glDeleteTextures(1, &roiTex_);
        roiTex_ = 0;
    }
    if (curveTex_ != 0) {
        glDeleteTextures(1, &curveTex_);
        curveTex_ = 0;
    }
    if (lutTex_ != 0) {
        glDeleteTextures(1, &lutTex_);
        lutTex_ = 0;
    }
    if (toneMapTex_ != 0) {
        glDeleteTextures(1, &toneMapTex_);
        toneMapTex_ = 0;
    }
    if (quadVbo_ != 0) {
        glDeleteBuffers(1, &quadVbo_);
        quadVbo_ = 0;
    }
    if (quadVao_ != 0) {
        glDeleteVertexArrays(1, &quadVao_);
        quadVao_ = 0;
    }
    shader_.destroy();
    proxyW_ = 0;
    proxyH_ = 0;
    hasRoi_ = false;
    hasCurve_ = false;
    hasLut_ = false;
    hasToneMapLut_ = false;
}

bool GlEngine::attachSurface(ANativeWindow* window, bool requestHdrSurface, std::string& errorOut) {
    detachSurface();
    if (!window) {
        errorOut = "null ANativeWindow";
        return false;
    }
    if (!initEglDisplay(errorOut)) {
        return false;
    }
    window_ = window;
    ANativeWindow_acquire(window_);

    const char* exts = eglQueryString(display_, EGL_EXTENSIONS);
    bool supportBt2020Hlg = hasExt(exts, "EGL_EXT_gl_colorspace_bt2020_hlg");
    bool supportFloat = hasExt(exts, "EGL_EXT_pixel_format_float");
    bool supportScrgb = hasExt(exts, "EGL_EXT_gl_colorspace_scrgb_linear");
    bool supportP3Pass = hasExt(exts, "EGL_EXT_gl_colorspace_display_p3_passthrough");
    bool supportP3 = hasExt(exts, "EGL_EXT_gl_colorspace_display_p3");

    EGLConfig chosenCfg = nullptr;
    EGLSurface chosenSurf = EGL_NO_SURFACE;
    SurfaceCapability chosenCap = SurfaceCapability::Sdr8Srgb;

    auto tryCreateSurface = [&](const EGLint* cfgAttribs, const EGLint* surfAttribs, SurfaceCapability cap) -> bool {
        EGLConfig cfg = nullptr;
        EGLint num = 0;
        if (!eglChooseConfig(display_, cfgAttribs, &cfg, 1, &num) || num <= 0 || !cfg) {
            return false;
        }
        EGLint visualId = 0;
        if (eglGetConfigAttrib(display_, cfg, EGL_NATIVE_VISUAL_ID, &visualId) && visualId != 0) {
            ANativeWindow_setBuffersGeometry(window_, 0, 0, visualId);
        }
        EGLSurface surf = eglCreateWindowSurface(display_, cfg, window_, surfAttribs);
        if (surf == EGL_NO_SURFACE) {
            return false;
        }
        chosenCfg = cfg;
        chosenSurf = surf;
        chosenCap = cap;
        return true;
    };

    // Tier 1a: Native 10-bit BT.2020 HLG (avoids Qualcomm/HyperOS FP16 scRGB 0.2x HWC dimming)
    if (requestHdrSurface && supportBt2020Hlg) {
        const EGLint cfg10[] = {
            EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT_KHR,
            EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
            EGL_RED_SIZE, 10,
            EGL_GREEN_SIZE, 10,
            EGL_BLUE_SIZE, 10,
            EGL_ALPHA_SIZE, 2,
            EGL_NONE
        };
        const EGLint surfHlg[] = {
            EGL_GL_COLORSPACE_KHR, EGL_GL_COLORSPACE_BT2020_HLG_EXT,
            EGL_NONE
        };
        tryCreateSurface(cfg10, surfHlg, SurfaceCapability::Hdr10BitHlg);
    }

    // Tier 1b: Fallback RGBA16F + scRGB linear
    if (chosenSurf == EGL_NO_SURFACE && requestHdrSurface && supportFloat && supportScrgb) {
        const EGLint cfg16f[] = {
            EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT_KHR,
            EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
            EGL_COLOR_COMPONENT_TYPE_EXT, EGL_COLOR_COMPONENT_TYPE_FLOAT_EXT,
            EGL_RED_SIZE, 16,
            EGL_GREEN_SIZE, 16,
            EGL_BLUE_SIZE, 16,
            EGL_ALPHA_SIZE, 16,
            EGL_NONE
        };
        const EGLint surfScrgb[] = {
            EGL_GL_COLORSPACE_KHR, EGL_GL_COLORSPACE_SCRGB_LINEAR_EXT,
            EGL_NONE
        };
        tryCreateSurface(cfg16f, surfScrgb, SurfaceCapability::HdrFp16Scrgb);
    }

    // Tier 2: 10-bit RGBA1010102 + Display P3
    if (chosenSurf == EGL_NO_SURFACE && (supportP3Pass || supportP3)) {
        const EGLint cfg10[] = {
            EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT_KHR,
            EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
            EGL_RED_SIZE, 10,
            EGL_GREEN_SIZE, 10,
            EGL_BLUE_SIZE, 10,
            EGL_ALPHA_SIZE, 2,
            EGL_NONE
        };
        const EGLint surfP3[] = {
            EGL_GL_COLORSPACE_KHR,
            supportP3Pass ? EGL_GL_COLORSPACE_DISPLAY_P3_PASSTHROUGH_EXT : EGL_GL_COLORSPACE_DISPLAY_P3_EXT,
            EGL_NONE
        };
        tryCreateSurface(cfg10, surfP3, SurfaceCapability::Sdr10P3);
    }

    // Tier 3: 8-bit Display P3
    if (chosenSurf == EGL_NO_SURFACE && (supportP3Pass || supportP3)) {
        const EGLint cfg8[] = {
            EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT_KHR,
            EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
            EGL_RED_SIZE, 8,
            EGL_GREEN_SIZE, 8,
            EGL_BLUE_SIZE, 8,
            EGL_ALPHA_SIZE, 8,
            EGL_NONE
        };
        const EGLint surfP3[] = {
            EGL_GL_COLORSPACE_KHR,
            supportP3Pass ? EGL_GL_COLORSPACE_DISPLAY_P3_PASSTHROUGH_EXT : EGL_GL_COLORSPACE_DISPLAY_P3_EXT,
            EGL_NONE
        };
        tryCreateSurface(cfg8, surfP3, SurfaceCapability::Sdr8P3);
    }

    // Tier 4: Baseline 8-bit sRGB
    if (chosenSurf == EGL_NO_SURFACE) {
        const EGLint cfg8[] = {
            EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT_KHR,
            EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
            EGL_RED_SIZE, 8,
            EGL_GREEN_SIZE, 8,
            EGL_BLUE_SIZE, 8,
            EGL_ALPHA_SIZE, 8,
            EGL_NONE
        };
        tryCreateSurface(cfg8, nullptr, SurfaceCapability::Sdr8Srgb);
    }

    if (chosenSurf == EGL_NO_SURFACE) {
        errorOut = "failed to create any EGLWindowSurface";
        detachSurface();
        return false;
    }

    const EGLint ctxAttribs[] = {
        EGL_CONTEXT_CLIENT_VERSION, 3,
        EGL_NONE
    };
    context_ = eglCreateContext(display_, chosenCfg, EGL_NO_CONTEXT, ctxAttribs);
    if (context_ == EGL_NO_CONTEXT) {
        eglDestroySurface(display_, chosenSurf);
        errorOut = "eglCreateContext failed";
        detachSurface();
        return false;
    }

    config_ = chosenCfg;
    surface_ = chosenSurf;
    capability_ = chosenCap;

    if (!eglMakeCurrent(display_, surface_, surface_, context_)) {
        errorOut = "eglMakeCurrent failed";
        detachSurface();
        return false;
    }

    if (!shader_.create(errorOut)) {
        detachSurface();
        return false;
    }
    createQuad(quadVao_, quadVbo_);

    EGLint sw = 1;
    EGLint sh = 1;
    eglQuerySurface(display_, surface_, EGL_WIDTH, &sw);
    eglQuerySurface(display_, surface_, EGL_HEIGHT, &sh);
    viewportW_ = static_cast<uint32_t>(std::max(1, sw));
    viewportH_ = static_cast<uint32_t>(std::max(1, sh));
    return true;
}

void GlEngine::resizeSurface(uint32_t width, uint32_t height) {
    viewportW_ = std::max<uint32_t>(1, width);
    viewportH_ = std::max<uint32_t>(1, height);
}

void GlEngine::detachSurface() {
    if (display_ != EGL_NO_DISPLAY) {
        if (context_ != EGL_NO_CONTEXT) {
            if (surface_ != EGL_NO_SURFACE) {
                eglMakeCurrent(display_, surface_, surface_, context_);
            }
            destroyGlResources();
            eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            eglDestroyContext(display_, context_);
            context_ = EGL_NO_CONTEXT;
        }
        if (surface_ != EGL_NO_SURFACE) {
            eglDestroySurface(display_, surface_);
            surface_ = EGL_NO_SURFACE;
        }
    }
    if (window_ != nullptr) {
        ANativeWindow_release(window_);
        window_ = nullptr;
    }
    config_ = nullptr;
}

void GlEngine::uploadProxyFromStore(const ImageStore& store) {
    if (context_ == EGL_NO_CONTEXT || surface_ == EGL_NO_SURFACE) return;
    eglMakeCurrent(display_, surface_, surface_, context_);

    uint32_t pw = 0;
    uint32_t ph = 0;
    std::vector<uint16_t> pixels;
    if (!store.copyProxyF16(pw, ph, pixels)) {
        return;
    }
    upload2dRgba16f(proxyTex_, pw, ph, pixels.data());
    proxyW_ = pw;
    proxyH_ = ph;
    hasRoi_ = false;
    roiW_ = 0;
    roiH_ = 0;
}

void GlEngine::updateCurveLut(const float* rgba256x4) {
    if (context_ == EGL_NO_CONTEXT || !rgba256x4) return;
    eglMakeCurrent(display_, surface_, surface_, context_);
    uploadCurve2dRgba16f(curveTex_, rgba256x4);
    hasCurve_ = true;
}

void GlEngine::clearCurveLut() {
    hasCurve_ = false;
}

void GlEngine::update3dLut(uint32_t size, const float* rgbaLut) {
    if (context_ == EGL_NO_CONTEXT || !rgbaLut || size < 2 || size > 65) return;
    eglMakeCurrent(display_, surface_, surface_, context_);
    uploadLut3dRgba16f(lutTex_, size, rgbaLut);
    lutSize_ = size;
    hasLut_ = true;
}

void GlEngine::clear3dLut() {
    hasLut_ = false;
    lutSize_ = 0;
}

void GlEngine::updateToneMapLut(const float* lut256) {
    if (context_ == EGL_NO_CONTEXT || !lut256) return;
    eglMakeCurrent(display_, surface_, surface_, context_);
    std::vector<float> rgba(256u * 4u);
    for (size_t i = 0; i < 256u; ++i) {
        float v = lut256[i];
        rgba[i * 4u] = v;
        rgba[i * 4u + 1u] = v;
        rgba[i * 4u + 2u] = v;
        rgba[i * 4u + 3u] = 1.0f;
    }
    uploadCurve2dRgba16f(toneMapTex_, rgba.data());
    hasToneMapLut_ = true;
}

void GlEngine::clearToneMapLut() {
    hasToneMapLut_ = false;
}

void GlEngine::updateRoiIfNeeded(const ImageStore& store, const RenderParams& params) {
    ActiveImageMetadata meta = store.metadata();
    if (meta.width == 0 || meta.height == 0 || params.zoom <= 1.55f || meta.width <= meta.proxyWidth) {
        hasRoi_ = false;
        return;
    }

    float srcAspect = static_cast<float>(meta.width) / static_cast<float>(meta.height);
    float viewportAspect = static_cast<float>(viewportW_) / static_cast<float>(std::max<uint32_t>(1, viewportH_));
    float rotAspect = ((params.rotQuarter & 1) != 0) ? (1.0f / std::max(srcAspect, 1e-4f)) : srcAspect;
    float cL = params.bypassCrop ? 0.0f : params.cropLeft;
    float cT = params.bypassCrop ? 0.0f : params.cropTop;
    float cR = params.bypassCrop ? 1.0f : params.cropRight;
    float cB = params.bypassCrop ? 1.0f : params.cropBottom;
    float outAspect = rotAspect * (std::max(cR - cL, 1e-4f) / std::max(cB - cT, 1e-4f));
    float fitX = (outAspect > viewportAspect) ? 1.0f : (outAspect / std::max(viewportAspect, 1e-4f));
    float fitY = (outAspect > viewportAspect) ? (viewportAspect / std::max(outAspect, 1e-4f)) : 1.0f;

    float minU = 1.0f;
    float maxU = 0.0f;
    float minV = 1.0f;
    float maxV = 0.0f;
    const float sx[2] = {0.0f, 1.0f};
    const float sy[2] = {0.0f, 1.0f};
    for (float uScreen : sx) {
        for (float vScreen : sy) {
            float qx = (uScreen - 0.5f - params.panX) / (fitX * params.zoom) + 0.5f;
            float qy = (vScreen - 0.5f - params.panY) / (fitY * params.zoom) + 0.5f;
            qx = std::max(0.0f, std::min(1.0f, qx));
            qy = std::max(0.0f, std::min(1.0f, qy));
            float su = 0.0f;
            float sv = 0.0f;
            mapOutputQToSourceUv(qx, qy, params, srcAspect, su, sv);
            minU = std::min(minU, su);
            maxU = std::max(maxU, su);
            minV = std::min(minV, sv);
            maxV = std::max(maxV, sv);
        }
    }

    minU = std::max(0.0f, minU - 0.02f);
    maxU = std::min(1.0f, maxU + 0.02f);
    minV = std::max(0.0f, minV - 0.02f);
    maxV = std::min(1.0f, maxV + 0.02f);
    if (maxU <= minU || maxV <= minV) {
        hasRoi_ = false;
        return;
    }

    uint32_t x0 = static_cast<uint32_t>(std::floor(minU * meta.width));
    uint32_t y0 = static_cast<uint32_t>(std::floor(minV * meta.height));
    uint32_t x1 = std::min(meta.width, static_cast<uint32_t>(std::ceil(maxU * meta.width)));
    uint32_t y1 = std::min(meta.height, static_cast<uint32_t>(std::ceil(maxV * meta.height)));
    uint32_t rw = x1 > x0 ? (x1 - x0) : 1;
    uint32_t rh = y1 > y0 ? (y1 - y0) : 1;

    // Only activate 1:1 ROI once zoomed in enough that the visible crop fits inside kMaxRoiDim
    if (rw > kMaxRoiDim || rh > kMaxRoiDim) {
        hasRoi_ = false;
        return;
    }

    // Reuse cached ROI texture if the needed source box is already fully inside it
    if (hasRoi_ && roiImgW_ == meta.width && roiImgH_ == meta.height &&
        x0 >= roiX_ && y0 >= roiY_ && (x0 + rw) <= (roiX_ + roiW_) && (y0 + rh) <= (roiY_ + roiH_)) {
        return;
    }

    // Pad ROI slightly so panning doesn't re-upload on every finger pixel
    uint32_t cx = x0 + rw / 2;
    uint32_t cy = y0 + rh / 2;
    uint32_t targetW = std::min(meta.width, std::min(kMaxRoiDim, std::max(rw + 256, rw)));
    uint32_t targetH = std::min(meta.height, std::min(kMaxRoiDim, std::max(rh + 256, rh)));
    uint32_t rx = (cx > targetW / 2) ? (cx - targetW / 2) : 0;
    uint32_t ry = (cy > targetH / 2) ? (cy - targetH / 2) : 0;
    if (rx + targetW > meta.width) rx = meta.width - targetW;
    if (ry + targetH > meta.height) ry = meta.height - targetH;

    std::vector<uint16_t> roiPixels;
    std::string err;
    if (!store.extractRoiF16(rx, ry, targetW, targetH, roiPixels, err)) {
        hasRoi_ = false;
        return;
    }
    upload2dRgba16f(roiTex_, targetW, targetH, roiPixels.data());
    roiX_ = rx;
    roiY_ = ry;
    roiW_ = targetW;
    roiH_ = targetH;
    roiImgW_ = meta.width;
    roiImgH_ = meta.height;
    hasRoi_ = true;
}

bool GlEngine::renderFrame(const ImageStore& store, const RenderParams& params, std::string& errorOut) {
    if (context_ == EGL_NO_CONTEXT || surface_ == EGL_NO_SURFACE || shader_.program == 0) {
        errorOut = "EGL surface not ready";
        return false;
    }
    if (!eglMakeCurrent(display_, surface_, surface_, context_)) {
        errorOut = "eglMakeCurrent failed";
        return false;
    }

    if (proxyTex_ == 0 && store.hasImage()) {
        uploadProxyFromStore(store);
    }

    glViewport(0, 0, static_cast<GLsizei>(viewportW_), static_cast<GLsizei>(viewportH_));
    if (capability_ == SurfaceCapability::HdrFp16Scrgb) {
        glClearColor(0.003f, 0.0033f, 0.0045f, 1.0f);
    } else if (capability_ == SurfaceCapability::Hdr10BitHlg) {
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    } else {
        glClearColor(0.039f, 0.043f, 0.055f, 1.0f);
    }
    glClear(GL_COLOR_BUFFER_BIT);

    if (proxyTex_ == 0 || !store.hasImage()) {
        eglSwapBuffers(display_, surface_);
        return true;
    }

    updateRoiIfNeeded(store, params);

    ActiveImageMetadata meta = store.metadata();
    float srcAspect = static_cast<float>(meta.width) / static_cast<float>(std::max<uint32_t>(1, meta.height));
    float viewportAspect = static_cast<float>(viewportW_) / static_cast<float>(std::max<uint32_t>(1, viewportH_));
    float roiRect[4] = {
        hasRoi_ ? (static_cast<float>(roiX_) / meta.width) : 0.0f,
        hasRoi_ ? (static_cast<float>(roiY_) / meta.height) : 0.0f,
        hasRoi_ ? (static_cast<float>(roiW_) / meta.width) : 1.0f,
        hasRoi_ ? (static_cast<float>(roiH_) / meta.height) : 1.0f,
    };

    int32_t outputMode = 1;
    if (capability_ == SurfaceCapability::Hdr10BitHlg) {
        outputMode = 7;
    } else if (capability_ == SurfaceCapability::HdrFp16Scrgb) {
        outputMode = (params.hdrPreviewEnabled && meta.isHdr) ? 0 : 6;
    } else if (capability_ == SurfaceCapability::Sdr8Srgb) {
        outputMode = 3;
    } else {
        outputMode = 1;
    }

    glUseProgram(shader_.program);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, proxyTex_);
    glUniform1i(shader_.uProxyTex, 0);

    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, hasRoi_ ? roiTex_ : proxyTex_);
    glUniform1i(shader_.uRoiTex, 1);

    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, hasCurve_ ? curveTex_ : proxyTex_);
    glUniform1i(shader_.uCurveTex, 2);

    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_3D, hasLut_ ? lutTex_ : 0);
    glUniform1i(shader_.uLutTex, 3);

    glActiveTexture(GL_TEXTURE4);
    glBindTexture(GL_TEXTURE_2D, hasToneMapLut_ ? toneMapTex_ : proxyTex_);
    glUniform1i(shader_.uToneMapTex, 4);

    bindParamsUniforms(
        shader_,
        params,
        srcAspect,
        viewportAspect,
        outputMode,
        0,
        false,
        nullptr,
        hasRoi_,
        roiRect,
        hasCurve_,
        hasLut_,
        lutSize_,
        hasToneMapLut_,
        meta.isHdr,
        params.hdrHeadroom);

    glBindVertexArray(quadVao_);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glBindVertexArray(0);

    eglSwapBuffers(display_, surface_);
    return true;
}

bool GlEngine::computeHistogram(
    const ImageStore& store,
    const RenderParams& params,
    HistogramResult& outHist,
    std::string& errorOut) {
    if (context_ == EGL_NO_CONTEXT || surface_ == EGL_NO_SURFACE || shader_.program == 0 || proxyTex_ == 0) {
        errorOut = "GL not ready for histogram";
        return false;
    }
    if (!eglMakeCurrent(display_, surface_, surface_, context_)) {
        errorOut = "eglMakeCurrent failed";
        return false;
    }

    if (histFbo_ == 0) {
        glGenTextures(1, &histTex_);
        glBindTexture(GL_TEXTURE_2D, histTex_);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kHistW, kHistH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glGenFramebuffers(1, &histFbo_);
        glBindFramebuffer(GL_FRAMEBUFFER, histFbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, histTex_, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    ActiveImageMetadata meta = store.metadata();
    float srcAspect = static_cast<float>(meta.width) / static_cast<float>(std::max<uint32_t>(1, meta.height));

    RenderParams histParams = params;
    histParams.zoom = 1.0f;
    histParams.panX = 0.0f;
    histParams.panY = 0.0f;
    histParams.bypassCrop = false;

    const float fullRect[4] = {0.0f, 0.0f, 1.0f, 1.0f};
    glBindFramebuffer(GL_FRAMEBUFFER, histFbo_);
    glViewport(0, 0, kHistW, kHistH);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glUseProgram(shader_.program);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, proxyTex_);
    glUniform1i(shader_.uProxyTex, 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, proxyTex_);
    glUniform1i(shader_.uRoiTex, 1);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, hasCurve_ ? curveTex_ : proxyTex_);
    glUniform1i(shader_.uCurveTex, 2);
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_3D, hasLut_ ? lutTex_ : 0);
    glUniform1i(shader_.uLutTex, 3);
    glActiveTexture(GL_TEXTURE4);
    glBindTexture(GL_TEXTURE_2D, hasToneMapLut_ ? toneMapTex_ : proxyTex_);
    glUniform1i(shader_.uToneMapTex, 4);

    bindParamsUniforms(
        shader_,
        histParams,
        srcAspect,
        static_cast<float>(kHistW) / static_cast<float>(kHistH),
        5, // HISTOGRAM_PASS
        1,
        true,
        fullRect,
        false,
        nullptr,
        hasCurve_,
        hasLut_,
        lutSize_,
        hasToneMapLut_,
        meta.isHdr,
        params.hdrHeadroom);

    glBindVertexArray(quadVao_);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glBindVertexArray(0);

    std::vector<uint8_t> rgba(kHistW * kHistH * 4u);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, kHistW, kHistH, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    outHist = HistogramResult{};
    uint32_t hdrCount = 0;
    const uint32_t total = kHistW * kHistH;
    for (uint32_t i = 0; i < total; ++i) {
        uint8_t r = rgba[i * 4u];
        uint8_t g = rgba[i * 4u + 1u];
        uint8_t b = rgba[i * 4u + 2u];
        uint8_t a = rgba[i * 4u + 3u];
        outHist.r[r]++;
        outHist.g[g]++;
        outHist.b[b]++;
        uint8_t y = static_cast<uint8_t>(std::min(255.0f, 0.229f * r + 0.692f * g + 0.079f * b));
        outHist.luma[y]++;
        // Alpha packs HDR luminance / 4.0; > 64 (~1.05 linear) indicates HDR specular headroom
        if (a > 66) {
            hdrCount++;
        }
    }
    outHist.hdrPercent = (100.0f * static_cast<float>(hdrCount)) / static_cast<float>(total);
    return true;
}

bool GlEngine::exportImage(
    const ImageStore& store,
    const ExportRequest& req,
    const float* curveRgba256x4,
    const float* toneMapLut256,
    uint32_t lutSize,
    const float* lutRgba,
    const std::function<void(int32_t doneTiles, int32_t totalTiles)>& onProgress,
    ExportOutput& out,
    std::string& errorOut) {
    ActiveImageMetadata meta = store.metadata();
    if (meta.width == 0 || meta.height == 0) {
        errorOut = "no active image to export";
        return false;
    }

    RenderParams p = req.params;
    p.bypassCrop = false;
    p.bypassEdits = false;
    p.zoom = 1.0f;
    p.panX = 0.0f;
    p.panY = 0.0f;

    uint32_t rotW = ((p.rotQuarter & 1) != 0) ? meta.height : meta.width;
    uint32_t rotH = ((p.rotQuarter & 1) != 0) ? meta.width : meta.height;
    float cropW = std::max(0.01f, p.cropRight - p.cropLeft);
    float cropH = std::max(0.01f, p.cropBottom - p.cropTop);
    uint32_t fullOutW = std::max<uint32_t>(1, static_cast<uint32_t>(std::lround(rotW * cropW)));
    uint32_t fullOutH = std::max<uint32_t>(1, static_cast<uint32_t>(std::lround(rotH * cropH)));

    uint32_t outW = fullOutW;
    uint32_t outH = fullOutH;
    if (req.maxLongEdge > 0 && std::max(fullOutW, fullOutH) > static_cast<uint32_t>(req.maxLongEdge)) {
        uint32_t maxE = static_cast<uint32_t>(req.maxLongEdge);
        if (fullOutW >= fullOutH) {
            outW = maxE;
            outH = std::max<uint32_t>(1, static_cast<uint32_t>(std::lround(static_cast<double>(fullOutH) * maxE / fullOutW)));
        } else {
            outH = maxE;
            outW = std::max<uint32_t>(1, static_cast<uint32_t>(std::lround(static_cast<double>(fullOutW) * maxE / fullOutH)));
        }
    }

    EGLDisplay dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (dpy == EGL_NO_DISPLAY) {
        errorOut = "export eglGetDisplay failed";
        return false;
    }
    EGLint maj = 0, min = 0;
    if (!eglInitialize(dpy, &maj, &min)) {
        errorOut = "export eglInitialize failed";
        return false;
    }

    const EGLint cfgAttribs[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT_KHR,
        EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
        EGL_RED_SIZE, 8,
        EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8,
        EGL_ALPHA_SIZE, 8,
        EGL_NONE
    };
    EGLConfig cfg = nullptr;
    EGLint num = 0;
    if (!eglChooseConfig(dpy, cfgAttribs, &cfg, 1, &num) || num <= 0) {
        errorOut = "export eglChooseConfig failed";
        return false;
    }
    const EGLint pbAttribs[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
    EGLSurface pbuf = eglCreatePbufferSurface(dpy, cfg, pbAttribs);
    const EGLint ctxAttribs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctxAttribs);
    if (pbuf == EGL_NO_SURFACE || ctx == EGL_NO_CONTEXT) {
        if (pbuf != EGL_NO_SURFACE) eglDestroySurface(dpy, pbuf);
        if (ctx != EGL_NO_CONTEXT) eglDestroyContext(dpy, ctx);
        errorOut = "export offscreen EGL creation failed";
        return false;
    }

    auto cleanupEgl = [&](GLuint fbo, GLuint fboTex, GLuint tileTex, GLuint proxyTex, GLuint cTex, GLuint lTex, GLuint tmTex, GLuint vao, GLuint vbo, ShaderProgram& sh) {
        if (fbo) glDeleteFramebuffers(1, &fbo);
        if (fboTex) glDeleteTextures(1, &fboTex);
        if (tileTex) glDeleteTextures(1, &tileTex);
        if (proxyTex) glDeleteTextures(1, &proxyTex);
        if (cTex) glDeleteTextures(1, &cTex);
        if (lTex) glDeleteTextures(1, &lTex);
        if (tmTex) glDeleteTextures(1, &tmTex);
        if (vbo) glDeleteBuffers(1, &vbo);
        if (vao) glDeleteVertexArrays(1, &vao);
        sh.destroy();
        eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        eglDestroyContext(dpy, ctx);
        eglDestroySurface(dpy, pbuf);
    };

    if (!eglMakeCurrent(dpy, pbuf, pbuf, ctx)) {
        eglDestroyContext(dpy, ctx);
        eglDestroySurface(dpy, pbuf);
        errorOut = "export eglMakeCurrent failed";
        return false;
    }

    ShaderProgram sh;
    GLuint vao = 0, vbo = 0, fbo = 0, fboTex = 0, tileTex = 0, proxyTex = 0, cTex = 0, lTex = 0, tmTex = 0;
    if (!sh.create(errorOut)) {
        cleanupEgl(fbo, fboTex, tileTex, proxyTex, cTex, lTex, tmTex, vao, vbo, sh);
        return false;
    }
    createQuad(vao, vbo);

    bool hasCurve = (curveRgba256x4 != nullptr);
    if (hasCurve) uploadCurve2dRgba16f(cTex, curveRgba256x4);
    bool hasLut = (lutRgba != nullptr && lutSize >= 2 && lutSize <= 65);
    if (hasLut) uploadLut3dRgba16f(lTex, lutSize, lutRgba);
    bool hasToneMapLut = (toneMapLut256 != nullptr);
    if (hasToneMapLut) {
        std::vector<float> tmRgba(256u * 4u);
        for (size_t i = 0; i < 256u; ++i) {
            float v = toneMapLut256[i];
            tmRgba[i * 4u] = v;
            tmRgba[i * 4u + 1u] = v;
            tmRgba[i * 4u + 2u] = v;
            tmRgba[i * 4u + 3u] = 1.0f;
        }
        uploadCurve2dRgba16f(tmTex, tmRgba.data());
    }

    // Prepare FBO sized up to kTileSize x kTileSize
    uint32_t fboW = std::min(kTileSize, outW);
    uint32_t fboH = std::min(kTileSize, outH);
    glGenTextures(1, &fboTex);
    glBindTexture(GL_TEXTURE_2D, fboTex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, static_cast<GLsizei>(fboW), static_cast<GLsizei>(fboH), 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fboTex, 0);

    out = ExportOutput{};
    out.outWidth = outW;
    out.outHeight = outH;
    out.rgba8.resize(static_cast<size_t>(outW) * outH * 4u);

    float srcAspect = static_cast<float>(meta.width) / static_cast<float>(std::max<uint32_t>(1, meta.height));
    int32_t sdrOutputMode = (req.colorSpaceMode == 1) ? 3 : 2; // 3=sRGB, 2=Display P3

    int32_t tilesX = static_cast<int32_t>((outW + kTileSize - 1) / kTileSize);
    int32_t tilesY = static_cast<int32_t>((outH + kTileSize - 1) / kTileSize);
    int32_t totalTiles = tilesX * tilesY + (req.generateGainmap ? 1 : 0);
    int32_t doneTiles = 0;

    std::vector<uint16_t> tileSrcPixels;
    std::vector<uint8_t> tileOutPixels;

    // Upload proxy as fallback when exporting small target resolution
    bool useProxyForAll = (std::max(outW, outH) <= meta.proxyWidth) && (std::abs(p.straightenDeg) < 0.01f);
    if (useProxyForAll || req.generateGainmap) {
        uint32_t pw = 0, ph = 0;
        std::vector<uint16_t> proxyPixels;
        if (store.copyProxyF16(pw, ph, proxyPixels)) {
            upload2dRgba16f(proxyTex, pw, ph, proxyPixels.data());
        }
    }

    for (int32_t ty = 0; ty < tilesY; ++ty) {
        for (int32_t tx = 0; tx < tilesX; ++tx) {
            uint32_t ox = static_cast<uint32_t>(tx) * kTileSize;
            uint32_t oy = static_cast<uint32_t>(ty) * kTileSize;
            uint32_t tw = std::min(kTileSize, outW - ox);
            uint32_t th = std::min(kTileSize, outH - oy);

            float tileUvRect[4] = {
                static_cast<float>(ox) / outW,
                static_cast<float>(oy) / outH,
                static_cast<float>(ox + tw) / outW,
                static_cast<float>(oy + th) / outH,
            };

            bool tileHasRoi = false;
            float roiRect[4] = {0.0f, 0.0f, 1.0f, 1.0f};
            if (!useProxyForAll) {
                float minU = 1.0f, maxU = 0.0f, minV = 1.0f, maxV = 0.0f;
                const float corners[4][2] = {
                    {tileUvRect[0], tileUvRect[1]},
                    {tileUvRect[2], tileUvRect[1]},
                    {tileUvRect[0], tileUvRect[3]},
                    {tileUvRect[2], tileUvRect[3]},
                };
                for (const auto& c : corners) {
                    float su = 0.0f, sv = 0.0f;
                    mapOutputQToSourceUv(c[0], c[1], p, srcAspect, su, sv);
                    minU = std::min(minU, su);
                    maxU = std::max(maxU, su);
                    minV = std::min(minV, sv);
                    maxV = std::max(maxV, sv);
                }
                float padU = 4.0f / meta.width;
                float padV = 4.0f / meta.height;
                minU = std::max(0.0f, minU - padU);
                maxU = std::min(1.0f, maxU + padU);
                minV = std::max(0.0f, minV - padV);
                maxV = std::min(1.0f, maxV + padV);

                if (maxU > minU && maxV > minV) {
                    uint32_t sx0 = static_cast<uint32_t>(std::floor(minU * meta.width));
                    uint32_t sy0 = static_cast<uint32_t>(std::floor(minV * meta.height));
                    uint32_t sx1 = std::min(meta.width, static_cast<uint32_t>(std::ceil(maxU * meta.width)));
                    uint32_t sy1 = std::min(meta.height, static_cast<uint32_t>(std::ceil(maxV * meta.height)));
                    uint32_t roiW = std::max<uint32_t>(1, sx1 - sx0);
                    uint32_t roiH = std::max<uint32_t>(1, sy1 - sy0);

                    if (!store.extractRoiF16(sx0, sy0, roiW, roiH, tileSrcPixels, errorOut)) {
                        cleanupEgl(fbo, fboTex, tileTex, proxyTex, cTex, lTex, tmTex, vao, vbo, sh);
                        return false;
                    }
                    upload2dRgba16f(tileTex, roiW, roiH, tileSrcPixels.data());
                    tileHasRoi = true;
                    roiRect[0] = static_cast<float>(sx0) / meta.width;
                    roiRect[1] = static_cast<float>(sy0) / meta.height;
                    roiRect[2] = static_cast<float>(roiW) / meta.width;
                    roiRect[3] = static_cast<float>(roiH) / meta.height;
                }
            }

            glBindFramebuffer(GL_FRAMEBUFFER, fbo);
            glViewport(0, 0, static_cast<GLsizei>(tw), static_cast<GLsizei>(th));
            glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);

            glUseProgram(sh.program);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, useProxyForAll ? proxyTex : tileTex);
            glUniform1i(sh.uProxyTex, 0);
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, tileHasRoi ? tileTex : proxyTex);
            glUniform1i(sh.uRoiTex, 1);
            glActiveTexture(GL_TEXTURE2);
            glBindTexture(GL_TEXTURE_2D, hasCurve ? cTex : proxyTex);
            glUniform1i(sh.uCurveTex, 2);
            glActiveTexture(GL_TEXTURE3);
            glBindTexture(GL_TEXTURE_3D, hasLut ? lTex : 0);
            glUniform1i(sh.uLutTex, 3);
            glActiveTexture(GL_TEXTURE4);
            glBindTexture(GL_TEXTURE_2D, hasToneMapLut ? tmTex : proxyTex);
            glUniform1i(sh.uToneMapTex, 4);

            bindParamsUniforms(
                sh,
                p,
                srcAspect,
                static_cast<float>(outW) / static_cast<float>(outH),
                sdrOutputMode,
                1, // top-down Bitmap orientation
                true,
                tileUvRect,
                tileHasRoi,
                roiRect,
                hasCurve,
                hasLut,
                lutSize,
                hasToneMapLut,
                meta.isHdr,
                p.hdrHeadroom);

            glBindVertexArray(vao);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
            glBindVertexArray(0);

            tileOutPixels.resize(static_cast<size_t>(tw) * th * 4u);
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(0, 0, static_cast<GLsizei>(tw), static_cast<GLsizei>(th), GL_RGBA, GL_UNSIGNED_BYTE, tileOutPixels.data());

            for (uint32_t row = 0; row < th; ++row) {
                uint8_t* dstRow = out.rgba8.data() + (static_cast<size_t>(oy + row) * outW + ox) * 4u;
                const uint8_t* srcRow = tileOutPixels.data() + static_cast<size_t>(row) * tw * 4u;
                std::memcpy(dstRow, srcRow, static_cast<size_t>(tw) * 4u);
            }

            doneTiles++;
            if (onProgress) onProgress(doneTiles, totalTiles);
        }
    }

    // Optional Ultra HDR Gainmap generation (1/8th scale, <= 1280px long edge)
    if (req.generateGainmap && proxyTex != 0) {
        uint32_t gmMaxEdge = std::min<uint32_t>(1280, std::max(outW, outH));
        uint32_t gmW = outW, gmH = outH;
        if (std::max(outW, outH) > gmMaxEdge) {
            if (outW >= outH) {
                gmW = gmMaxEdge;
                gmH = std::max<uint32_t>(1, static_cast<uint32_t>(std::lround(static_cast<double>(outH) * gmMaxEdge / outW)));
            } else {
                gmH = gmMaxEdge;
                gmW = std::max<uint32_t>(1, static_cast<uint32_t>(std::lround(static_cast<double>(outW) * gmMaxEdge / outH)));
            }
        }
        // Reallocate FBO texture to Gainmap size
        GLuint gmTex = 0;
        glGenTextures(1, &gmTex);
        glBindTexture(GL_TEXTURE_2D, gmTex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, static_cast<GLsizei>(gmW), static_cast<GLsizei>(gmH), 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gmTex, 0);

        auto renderGainmapPass = [&](float capRatio, std::vector<uint8_t>& outRgba) {
            glViewport(0, 0, static_cast<GLsizei>(gmW), static_cast<GLsizei>(gmH));
            glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            glUseProgram(sh.program);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, proxyTex);
            glUniform1i(sh.uProxyTex, 0);
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, proxyTex);
            glUniform1i(sh.uRoiTex, 1);
            glActiveTexture(GL_TEXTURE2);
            glBindTexture(GL_TEXTURE_2D, hasCurve ? cTex : proxyTex);
            glUniform1i(sh.uCurveTex, 2);
            glActiveTexture(GL_TEXTURE3);
            glBindTexture(GL_TEXTURE_3D, hasLut ? lTex : 0);
            glUniform1i(sh.uLutTex, 3);
            glActiveTexture(GL_TEXTURE4);
            glBindTexture(GL_TEXTURE_2D, hasToneMapLut ? tmTex : proxyTex);
            glUniform1i(sh.uToneMapTex, 4);
            const float fullRect[4] = {0.0f, 0.0f, 1.0f, 1.0f};
            bindParamsUniforms(
                sh, p, srcAspect,
                static_cast<float>(gmW) / static_cast<float>(gmH),
                4, // GAINMAP_PASS
                1,
                true,
                fullRect,
                false,
                nullptr,
                hasCurve,
                hasLut,
                lutSize,
                hasToneMapLut,
                meta.isHdr,
                capRatio);
            glBindVertexArray(vao);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
            glBindVertexArray(0);
            outRgba.resize(static_cast<size_t>(gmW) * gmH * 4u);
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(0, 0, static_cast<GLsizei>(gmW), static_cast<GLsizei>(gmH), GL_RGBA, GL_UNSIGNED_BYTE, outRgba.data());
        };

        float probeCap = std::max(1.5f, p.hdrHeadroom);
        std::vector<uint8_t> gmProbeRgba;
        renderGainmapPass(probeCap, gmProbeRgba);

        uint32_t hist[256] = {};
        size_t pxCount = static_cast<size_t>(gmW) * gmH;
        for (size_t i = 0; i < pxCount; ++i) {
            hist[gmProbeRgba[i * 4u]]++;
        }
        size_t p999Target = static_cast<size_t>(pxCount * 0.999);
        size_t acc = 0;
        uint8_t p999Bin = 0;
        for (int b = 0; b < 256; ++b) {
            acc += hist[b];
            if (acc >= p999Target) {
                p999Bin = static_cast<uint8_t>(b);
                break;
            }
        }
        float p999Ratio = std::exp2((static_cast<float>(p999Bin) / 255.0f) * std::log2(probeCap));
        p999Ratio = std::min(probeCap, std::max(1.0f, p999Ratio));

        if (p999Ratio >= 1.25f) {
            std::vector<uint8_t> gmFinalRgba;
            renderGainmapPass(p999Ratio, gmFinalRgba);
            out.hasGainmap = true;
            out.gmWidth = gmW;
            out.gmHeight = gmH;
            out.gmMaxRatio = p999Ratio;
            out.gmAlpha8.resize(pxCount);
            for (size_t i = 0; i < pxCount; ++i) {
                out.gmAlpha8[i] = gmFinalRgba[i * 4u];
            }
        }
        glDeleteTextures(1, &gmTex);
        doneTiles++;
        if (onProgress) onProgress(doneTiles, totalTiles);
    }

    cleanupEgl(fbo, fboTex, tileTex, proxyTex, cTex, lTex, tmTex, vao, vbo, sh);
    return true;
}

} // namespace sony_editor
