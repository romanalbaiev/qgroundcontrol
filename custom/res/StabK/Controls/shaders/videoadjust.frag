#version 440
// Stab-K GCS: picture adjustments for the USB capture video (UsbVideoView)

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float brightness;   // added to every channel, -0.5..0.5
    float contrast;     // around mid grey, 0.5..2
    float saturation;   // 0 grey .. 2
    float gamma;        // >1 lifts the shadows
    float sharpness;    // unsharp mask amount, 0..2
    vec2 texel;         // one source pixel in texture coordinates
};
layout(binding = 1) uniform sampler2D source;

void main()
{
    vec4 c = texture(source, qt_TexCoord0);
    vec3 rgb = c.rgb;
    if (sharpness > 0.0) {
        vec3 blur = (texture(source, qt_TexCoord0 + vec2(texel.x, 0.0)).rgb
                   + texture(source, qt_TexCoord0 - vec2(texel.x, 0.0)).rgb
                   + texture(source, qt_TexCoord0 + vec2(0.0, texel.y)).rgb
                   + texture(source, qt_TexCoord0 - vec2(0.0, texel.y)).rgb) * 0.25;
        rgb += sharpness * (rgb - blur);
    }
    rgb = (rgb - 0.5) * contrast + 0.5 + brightness;
    float luma = dot(rgb, vec3(0.2126, 0.7152, 0.0722));
    rgb = mix(vec3(luma), rgb, saturation);
    rgb = pow(clamp(rgb, 0.0, 1.0), vec3(1.0 / gamma));
    fragColor = vec4(rgb, c.a) * qt_Opacity;
}
