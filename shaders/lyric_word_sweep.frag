#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

// Strictly std140 16-byte aligned uniform block for Qt 6 RHI / ShaderTools (qsb).
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;        // offset 0   (64B)
    float qt_Opacity;      // offset 64  (4B)
    float uProgress;       // offset 68  (4B)  - 0.0 = upcoming, 1.0 = fully sung
    float uGlowStrength;   // offset 72  (4B)  - scales soft optical bloom halo
    vec4 uActiveColor;     // offset 80  (16B) - premultiplied by Qt Quick QColor
    vec4 uBaseColor;       // offset 96  (16B) - premultiplied by Qt Quick QColor
    vec2 uTexelSize;       // offset 112 (8B)  - 1.0 / layerPixelSize (ESSL 100 safe)
};

layout(binding = 1) uniform sampler2D uSource;

void main() {
    vec2 uv = qt_TexCoord0;
    vec4 src = texture(uSource, uv);
    float glyphAlpha = src.a;

    // Qt Quick uploads QColor uniforms premultiplied by alpha. Un-premultiply once so
    // upcoming glyphs NEVER double-darken (no "flash dark/black before highlighting")!
    vec3 activeRgb = (uActiveColor.a > 0.0001) ? (uActiveColor.rgb / uActiveColor.a) : vec3(1.0);
    vec3 baseRgb   = (uBaseColor.a   > 0.0001) ? (uBaseColor.rgb   / uBaseColor.a)   : activeRgb;

    // Continuous liquid feathered frontier from left stroke to right stroke
    float progress = clamp(uProgress, 0.0, 1.0);
    float p = mix(-0.02, 1.14, progress);
    float edge = smoothstep(p + 0.06, p - 0.16, uv.x);

    // Subtle 9-tap isotropic optical Gaussian bloom around sung pixels
    float glowAmt = clamp(uGlowStrength, 0.0, 1.2);
    float bloom = 0.0;
    if (glowAmt > 0.001 && progress > 0.001) {
        vec2 texel = max(uTexelSize, vec2(0.0005));
        vec2 r1 = texel * 1.65;
        vec2 r2 = texel * 3.10;

        float c0 = glyphAlpha * 0.22;
        float c1 = (
            texture(uSource, uv + vec2( r1.x,  0.0)).a +
            texture(uSource, uv + vec2(-r1.x,  0.0)).a +
            texture(uSource, uv + vec2( 0.0,  r1.y)).a +
            texture(uSource, uv + vec2( 0.0, -r1.y)).a
        ) * 0.125;
        float c2 = (
            texture(uSource, uv + vec2( r2.x,  r2.y)).a +
            texture(uSource, uv + vec2(-r2.x,  r2.y)).a +
            texture(uSource, uv + vec2( r2.x, -r2.y)).a +
            texture(uSource, uv + vec2(-r2.x, -r2.y)).a
        ) * 0.07;

        float haloEdge = smoothstep(p + 0.08, p - 0.20, uv.x);
        bloom = (c0 + c1 + c2) * haloEdge * glowAmt;
    }

    // Interpolate straight RGB & straight Alpha so edge=0.0 matches unshaded Text bit-for-bit!
    vec3 glyphRgb = mix(baseRgb, activeRgb, edge);
    float glyphA  = mix(uBaseColor.a, uActiveColor.a, edge);

    float coreAlpha = glyphAlpha * glyphA;
    float haloAlpha = clamp(bloom * 0.34, 0.0, 0.65);

    float alpha = clamp(coreAlpha + haloAlpha * (1.0 - coreAlpha), 0.0, 1.0);
    float haloWeight = (haloAlpha * (1.0 - coreAlpha)) / max(alpha, 0.0001);
    vec3 rgb = mix(glyphRgb, activeRgb, clamp(haloWeight, 0.0, 1.0));

    // Whisper-soft sheen on the active singing frontier
    float crest = edge * (1.0 - edge) * 4.0 * min(glowAmt, 1.0);
    rgb = min(rgb + vec3(0.06 * crest), vec3(1.0));

    // Single exact premultiplied alpha output for Qt Quick Scene Graph
    fragColor = vec4(rgb * alpha, alpha) * qt_Opacity;
}
