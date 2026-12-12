#pragma once

#include <GLES3/gl3.h>
#include <string>

namespace sony_editor {

struct ShaderProgram {
    GLuint program = 0;

    // Geometry uniforms
    GLint uCropRect = -1;
    GLint uRotQuarter = -1;
    GLint uStraightenRad = -1;
    GLint uFlip = -1;
    GLint uViewportAspect = -1;
    GLint uSrcAspect = -1;
    GLint uZoom = -1;
    GLint uPan = -1;
    GLint uBypassCrop = -1;
    GLint uIsTileExport = -1;
    GLint uTileUvRect = -1;
    GLint uFlipY = -1;

    // Texture & ROI uniforms
    GLint uProxyTex = -1;
    GLint uRoiTex = -1;
    GLint uHasRoi = -1;
    GLint uRoiUvRect = -1;
    GLint uCurveTex = -1;
    GLint uHasCurve = -1;
    GLint uLutTex = -1;
    GLint uHasLut = -1;
    GLint uLutStrength = -1;
    GLint uLutSize = -1;
    GLint uToneMapTex = -1;
    GLint uHasToneMapLut = -1;

    // Light uniforms
    GLint uExposure = -1;
    GLint uBrightness = -1;
    GLint uContrast = -1;
    GLint uHighlights = -1;
    GLint uShadows = -1;
    GLint uWhites = -1;
    GLint uBlacks = -1;

    // Color & HSL uniforms
    GLint uTemp = -1;
    GLint uTint = -1;
    GLint uVibrance = -1;
    GLint uSaturation = -1;
    GLint uHueShift = -1;
    GLint uHslHue = -1;
    GLint uHslSat = -1;
    GLint uHslLum = -1;

    // Tone mapping & Output uniforms
    GLint uToneMappingMode = -1;
    GLint uShoulderKnee = -1;
    GLint uHdrHeadroom = -1;
    GLint uDisplayHdrRatio = -1;
    GLint uOutputMode = -1;
    GLint uBypassEdits = -1;
    GLint uIsHdrSource = -1;
    GLint uGainmapMaxRatio = -1;

    bool create(std::string& errorOut);
    void destroy();
};

} // namespace sony_editor
