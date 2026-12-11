#version 450

layout(location = 0) in vec2 image_uv;
layout(location = 0) out vec4 color;
layout(set = 0, binding = 0) uniform sampler2D image_texture;

layout(push_constant) uniform SpriteParams {
    // First MXVK sprite parameter, in seconds since the demo started rendering.
    layout(offset = 32) float time;
} sprite;

void main() {
    color = texture(image_texture, image_uv);
}
