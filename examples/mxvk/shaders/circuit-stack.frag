#version 450

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 out_color;
layout(binding = 0) uniform sampler2D cells;
layout(binding = 2) uniform sampler2DArray blocks;

layout(push_constant) uniform View {
    vec2 screen;
    layout(offset = 32) vec4 orbit;
} view;

const ivec2 board = ivec2(12, 18);
const vec3 light = vec3(-0.43, 0.62, 0.65);
const float far_distance = 1e8;

vec2 box_span(vec3 origin, vec3 inv_ray, vec3 center, vec3 half_size, out vec3 normal) {
    vec3 a = (center - half_size - origin) * inv_ray;
    vec3 b = (center + half_size - origin) * inv_ray;
    vec3 near_axis = min(a, b);
    vec3 far_axis = max(a, b);
    float enter = max(near_axis.x, max(near_axis.y, near_axis.z));
    float leave = min(far_axis.x, min(far_axis.y, far_axis.z));
    normal = -sign(inv_ray) * vec3(equal(near_axis, vec3(enter)));
    return vec2(enter, leave);
}

float box_hit(vec3 origin, vec3 inv_ray, vec3 center, vec3 half_size, out vec3 normal) {
    vec2 span = box_span(origin, inv_ray, center, half_size, normal);
    return span.x > 0.0 && span.x < span.y ? span.x : far_distance;
}

void main() {
    vec2 canvas = (uv - 0.5) * vec2(view.screen.x / view.screen.y, -1.0);
    canvas.x += 0.16;

    float yaw = view.orbit.x;
    float pitch = view.orbit.y;
    float roll = view.orbit.z;
    vec3 center = vec3(vec2(board) * 0.5, 0.0);
    vec3 offset = vec3(sin(yaw) * cos(pitch), sin(pitch), cos(yaw) * cos(pitch));
    vec3 eye = center + (27.0 / view.orbit.w) * offset;
    vec3 front = -offset;
    // This basis stays defined even when the camera passes over either pole.
    vec3 right = vec3(cos(yaw), 0.0, -sin(yaw));
    vec3 up = cross(right, front);
    vec3 rolled_right = cos(roll) * right + sin(roll) * up;
    vec3 rolled_up = cos(roll) * up - sin(roll) * right;
    vec3 ray = normalize(front + 0.96 * (canvas.x * rolled_right + canvas.y * rolled_up));
    vec3 inv_ray = mix(vec3(-1.0), vec3(1.0), greaterThanEqual(ray, vec3(0.0))) /
                   max(abs(ray), vec3(0.00001));

    vec3 normal;
    vec2 outer = box_span(eye, inv_ray, center, center + vec3(0.23, 0.23, 0.50), normal);
    if (outer.x >= outer.y || outer.y <= 0.0) {
        out_color = vec4(0.0);
        return;
    }

    float closest = far_distance;
    vec3 color = vec3(0.0);
    float grid_z = ray.z < 0.0 ? -0.48 : 0.48;
    float grid_t = (grid_z - eye.z) * inv_ray.z;
    vec2 grid_pos = (eye + grid_t * ray).xy;
    if (grid_t > 0.0 && all(greaterThanEqual(grid_pos, vec2(0.0))) &&
        all(lessThanEqual(grid_pos, vec2(board)))) {
        vec2 grid = abs(fract(grid_pos) - 0.5);
        float line = smoothstep(0.465, 0.5, max(grid.x, grid.y));
        color = mix(vec3(0.025, 0.046, 0.065), vec3(0.08, 0.18, 0.23), line);
        closest = grid_t;
    }

    // Four solid rails keep the frame visible from the rear and on edge.
    for (int i = 0; i < 4; ++i) {
        bool vertical = i < 2;
        float side = i % 2 == 0 ? -1.0 : 1.0;
        vec3 rail = vertical ? vec3(center.x + side * (center.x + 0.115), center.y, 0.0)
                             : vec3(center.x, center.y + side * (center.y + 0.115), 0.0);
        vec3 size = vertical ? vec3(0.115, center.y, 0.50) : vec3(center.x + 0.23, 0.115, 0.50);
        float hit = box_hit(eye, inv_ray, rail, size, normal);
        if (hit < closest) {
            closest = hit;
            color = vec3(0.18, 0.52, 0.62) * (0.55 + 0.45 * abs(normal.z));
        }
    }

    vec2 inner = box_span(eye, inv_ray, center, center + vec3(0.0, 0.0, 0.48), normal);
    float t = max(inner.x, 0.0);
    if (t < min(inner.y, closest)) {
        // Visit only the cells the ray crosses, in order from near to far.
        vec2 start = (eye + (t + 0.0001) * ray).xy;
        ivec2 cell = clamp(ivec2(floor(start)), ivec2(0), board - 1);
        ivec2 step_dir = ivec2(sign(inv_ray.xy));
        vec2 next_t = (vec2(cell + max(step_dir, ivec2(0))) - eye.xy) * inv_ray.xy;
        if (abs(ray.x) < 0.00001)
            next_t.x = far_distance;
        if (abs(ray.y) < 0.00001)
            next_t.y = far_distance;

        for (int i = 0; i < board.x + board.y && t < min(inner.y, closest); ++i) {
            if (any(lessThan(cell, ivec2(0))) || any(greaterThanEqual(cell, board)))
                break;
            int state = int(round(texelFetch(cells, ivec2(cell.x, board.y - 1 - cell.y), 0).a * 255.0));
            if (state != 0) {
                bool guide = state < 128;
                vec3 block = vec3(vec2(cell) + 0.5, guide ? -0.29 : 0.0);
                vec3 size = vec3(0.454, 0.454, guide ? 0.07 : 0.37);
                float hit = box_hit(eye, inv_ray, block, size, normal);
                if (hit < closest) {
                    vec3 local = (eye + hit * ray - block) / size;
                    vec2 face = abs(normal.z) > 0.5 ? vec2(local.x * normal.z, local.y)
                              : abs(normal.y) > 0.5 ? vec2(local.x, -local.z * normal.y)
                              : vec2(-local.z * normal.x, local.y);
                    float border = max(abs(face.x), abs(face.y));
                    if (!guide || abs(normal.z) < 0.5 || border >= 0.87) {
                        vec2 tex_uv = clamp(vec2(face.x, -face.y) * 0.5 + 0.5, 0.0, 1.0);
                        float layer = float((state & 127) - 1);
                        vec3 texel = textureLod(blocks, vec3(tex_uv, layer), 0.0).rgb;
                        float shade = 0.55 + 0.45 * max(0.0, dot(normal, light));
                        color = guide ? max(texel * 0.7, vec3(0.19)) : texel * shade;
                        closest = hit;
                        break;
                    }
                }
            }

            if (next_t.x < next_t.y) {
                t = next_t.x;
                next_t.x += abs(inv_ray.x);
                cell.x += step_dir.x;
            } else {
                t = next_t.y;
                next_t.y += abs(inv_ray.y);
                cell.y += step_dir.y;
            }
        }
    }
    out_color = vec4(color, closest < far_distance ? 1.0 : 0.0);
}
