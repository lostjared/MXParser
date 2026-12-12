#version 450

layout(location = 0) in vec2 image_uv;
layout(location = 0) out vec4 color;
layout(set = 0, binding = 0) uniform sampler2D image_texture;

layout(push_constant) uniform SpriteParams {
    layout(offset = 32) float time;
} sprite;

void main() {
    vec4 texel = texture(image_texture, image_uv);
    const float cycle_seconds = 6.0;
    const float two_pi = 6.28318530718;
    float cycle = fract(sprite.time / cycle_seconds);
    vec3 phase = two_pi * (cycle - vec3(0.0, 1.0 / 3.0, 2.0 / 3.0));
    vec3 tint = 0.65 + 0.35 * cos(phase);
    color = vec4(texel.rgb * tint, texel.a);
}
