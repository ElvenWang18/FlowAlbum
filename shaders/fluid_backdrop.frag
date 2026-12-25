#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

// Strictly std140 16-byte aligned uniform block for Qt 6 RHI / ShaderTools.
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;      // offset 0   (64B)
    float qt_Opacity;    // offset 64  (4B)
    float uTime;         // offset 68  (4B)
    float uIntensity;    // offset 72  (4B)
    float uAspect;       // offset 76  (4B)
    vec4 uColor0;        // offset 80  (16B) - Primary accent
    vec4 uColor1;        // offset 96  (16B) - Secondary harmonious hue
    vec4 uColor2;        // offset 112 (16B) - Soft luminous highlight
    vec4 uColor3;        // offset 128 (16B) - Deep ambient foundation
};

// Restrained organic domain warping for calm, dark-velvet Apple Music atmosphere.
vec2 organicWarp(vec2 p, float t) {
    vec2 w = p;
    w.x += 0.12 * sin(p.y * 1.9 + t * 0.34) + 0.06 * cos((p.x + p.y) * 1.5 - t * 0.25);
    w.y += 0.12 * cos(p.x * 1.7 - t * 0.30) + 0.06 * sin((p.x - p.y) * 1.4 + t * 0.23);
    return w;
}

// Interleaved Gradient Noise (Jimenez 2014) for ultra-subtle film micro-grain & anti-banding.
float interleavedGradientNoise(vec2 pixelCoord) {
    vec3 magic = vec3(0.06711056, 0.00583715, 52.9829189);
    return fract(magic.z * fract(dot(pixelCoord, magic.xy)));
}

void main() {
    vec2 uv = qt_TexCoord0;
    float aspect = max(uAspect, 0.25);

    vec2 p = (uv - 0.5) * vec2(aspect, 1.0);
    float t = uTime;

    vec2 wp = organicWarp(p, t);
    vec2 wp2 = organicWarp(wp * 0.85, -t * 0.55);

    // 4 slowly drifting soft velvet ambient clouds
    vec2 c0 = vec2(-0.32 * aspect + 0.20 * sin(t * 0.24), -0.16 + 0.18 * cos(t * 0.19));
    vec2 c1 = vec2( 0.34 * aspect + 0.22 * cos(t * 0.21),  0.14 + 0.20 * sin(t * 0.26));
    vec2 c2 = vec2( 0.04 * aspect + 0.26 * sin(t * 0.16 + 1.4), -0.24 + 0.16 * cos(t * 0.22 + 0.8));
    vec2 c3 = vec2(-0.16 * aspect + 0.24 * cos(t * 0.18 + 2.3),  0.26 + 0.15 * sin(t * 0.20 + 1.1));

    float b0 = exp(-dot(wp - c0, wp - c0) * 1.32);
    float b1 = exp(-dot(wp - c1, wp - c1) * 1.24);
    float b2 = exp(-dot(wp2 - c2, wp2 - c2) * 1.70);
    float b3 = exp(-dot(wp2 - c3, wp2 - c3) * 1.08);

    // Deep dark-velvet foundation (replaces redundant black scrim overlay cleanly)
    vec3 velvet = vec3(0.048, 0.050, 0.058);
    vec3 baseCanvas = mix(velvet, uColor3.rgb * 0.62, 0.55);
    vec3 field = baseCanvas;
    field += uColor0.rgb * (b0 * 0.31);
    field += uColor1.rgb * (b1 * 0.25);
    field += uColor2.rgb * (b2 * 0.14);
    field += uColor3.rgb * (b3 * 0.24);

    // Refined saturation curve: rich dark-velvet tones in shadows/midtones,
    // softly taming neon highlights without washing out into gray.
    float preLum = dot(field, vec3(0.2126, 0.7152, 0.0722));
    float sat = mix(0.88, 0.72, smoothstep(0.14, 0.42, preLum));
    field = mix(vec3(preLum), field, sat);

    // Gentle shadow toe for deeper velvet contrast
    field = pow(max(field, vec3(0.0)), vec3(1.06));

    vec3 col = mix(velvet, field, clamp(uIntensity, 0.25, 1.15));

    // Refined luminance safety ceiling (maxSafeLum = 0.24) for crisp white lyrics readability
    float lum = dot(col, vec3(0.2126, 0.7152, 0.0722));
    const float maxSafeLum = 0.24;
    if (lum > maxSafeLum) {
        float compressed = maxSafeLum + (lum - maxSafeLum) / (1.0 + (lum - maxSafeLum) * 4.5);
        col *= (compressed / max(lum, 0.0001));
    }

    // Subtle cinema vignette + grounded bottom floor
    float distCenter = length((uv - vec2(0.5, 0.46)) * vec2(1.08, 1.0));
    float vignette = 1.0 - smoothstep(0.36, 1.20, distCenter) * 0.34;
    float bottomGround = mix(1.0, 0.76, smoothstep(0.68, 1.0, uv.y));
    col *= vignette * bottomGround;

    // Ultra-subtle 1.5% film micro-grain dither to completely eliminate 8-bit dark banding
    float grain = interleavedGradientNoise(gl_FragCoord.xy) - 0.5;
    col = clamp(col + grain * 0.015, 0.0, 1.0);

    fragColor = vec4(col * qt_Opacity, qt_Opacity);
}
