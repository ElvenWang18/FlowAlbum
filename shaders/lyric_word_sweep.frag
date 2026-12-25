#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

// Strictly std140 16-byte aligned uniform block for Qt 6 RHI / ShaderTools (qsb).
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;        // offset 0   (64B)
    float qt_Opacity;      // offset 64  (4B)
    float uProgress;       // offset 68  (4B)  - 0.0 = upcoming, 1.0 = fully sung
    float uGlowStrength;   // offset 72  (4B)  - scales soft optical bloom halo
    vec4 uActiveColor;     // offset 80  (16B) - std140 aligned to 16B
    vec4 uBaseColor;       // offset 96  (16B)
    vec2 uTexelSize;       // offset 112 (8B)  - 1.0 / layerPixelSize (ESSL 100 safe)
};

layout(binding = 1) uniform sampler2D uSource;

void main() {
    vec2 uv = qt_TexCoord0;
    vec4 src = texture(uSource, uv);
    float glyphAlpha = src.a;

    // Map [0, 1] progress across the full 22% feathered frontier so 0.0 is completely
    // unsung and 1.0 finishes 100% luminous without leaving a dim trailing edge.
    float progress = clamp(uProgress, 0.0, 1.0);
    float p = mix(-0.045, 1.185, progress);

    // Apple Music liquid feathered sweep (1.0 = fully sung, 0.0 = upcoming, 22% feather)
    float edge = smoothstep(p + 0.04, p - 0.18, uv.x);

    // 9-tap lightweight isotropic optical Gaussian bloom around sung pixels
    float glowAmt = clamp(uGlowStrength, 0.0, 1.5);
    float bloom = 0.0;
    if (glowAmt > 0.001 && progress > 0.001) {
        vec2 texel = max(uTexelSize, vec2(0.0005));
        vec2 r1 = texel * 1.75;
        vec2 r2 = texel * 3.35;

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

        float haloEdge = smoothstep(p + 0.10, p - 0.22, uv.x);
        bloom = (c0 + c1 + c2) * haloEdge * glowAmt;
    }

    // Core glyph color smoothly blended across the liquid frontier (zero hard clip / ghosting)
    vec4 glyphCol = mix(uBaseColor, uActiveColor, edge);
    float coreAlpha = glyphAlpha * glyphCol.a;
    float haloAlpha = clamp(bloom * 0.44, 0.0, 0.80);

    float alpha = clamp(coreAlpha + haloAlpha * (1.0 - coreAlpha), 0.0, 1.0);
    float haloWeight = (haloAlpha * (1.0 - coreAlpha)) / max(alpha, 0.0001);
    vec3 rgb = mix(glyphCol.rgb, uActiveColor.rgb, clamp(haloWeight, 0.0, 1.0));

    // Gentle luminous sheen right on the active singing wave crest
    float crest = edge * (1.0 - edge) * 4.0 * min(glowAmt, 1.0);
    rgb = min(rgb + vec3(0.10 * crest), vec3(1.0));

    // Strictly premultiplied alpha output for Qt Quick Scene Graph
    fragColor = vec4(rgb * alpha, alpha) * qt_Opacity;
}
