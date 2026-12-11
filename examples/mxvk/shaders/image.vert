#version 450

layout(location = 0) in vec2 position;
layout(location = 1) in vec2 uv;
layout(location = 0) out vec2 image_uv;

// The first three pairs of floats in MXVK's sprite push constants.
layout(push_constant) uniform SpriteGeometry {
    vec2 screen_size;
    vec2 sprite_position;
    vec2 sprite_size;
} geometry;

void main() {
    vec2 pixel = geometry.sprite_position + position * geometry.sprite_size;
    gl_Position = vec4(2.0 * pixel / geometry.screen_size - 1.0, 0.0, 1.0);
    image_uv = uv;
}
