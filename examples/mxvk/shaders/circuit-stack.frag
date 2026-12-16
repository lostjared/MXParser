#version 450

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 out_color;
layout(binding = 0) uniform sampler2D cells;

layout(push_constant) uniform View {
    vec2 screen;
    layout(offset = 32) vec4 orbit;
} view;

const ivec2 board = ivec2(12, 18);
const vec3 light = vec3(-0.43, 0.62, 0.65);

// The shader reads one texel per occupied cell and shades an extruded block.
float intersect_block(vec3 origin, vec3 inv_ray, vec3 center, vec3 half_size, out vec3 normal) {
    vec3 a = (center - half_size - origin) * inv_ray;
    vec3 b = (center + half_size - origin) * inv_ray;
    vec3 near_axis = min(a, b);
    vec3 far_axis = max(a, b);
    float enter = max(near_axis.x, max(near_axis.y, near_axis.z));
    float leave = min(far_axis.x, min(far_axis.y, far_axis.z));
    normal = -sign(inv_ray) * vec3(equal(near_axis, vec3(enter)));
    return enter > 0.0 && enter < leave ? enter : 1e8;
}

void main() {
    vec2 canvas = (uv - 0.5) * vec2(view.screen.x / view.screen.y, -1.0);
    vec3 background = mix(vec3(0.027, 0.045, 0.087), vec3(0.061, 0.106, 0.145),
                          1.0 - smoothstep(0.0, 1.0, length(canvas + vec2(0.18, 0.0))));
    float stripes = 1.0 - smoothstep(0.0, 0.035, abs(fract((canvas.x + canvas.y) * 16.0) - 0.5));
    background += stripes * vec3(0.009, 0.016, 0.019);

    float yaw = view.orbit.x;
    float pitch = view.orbit.y;
    vec3 center = vec3(vec2(board) * 0.5, 0.0);
    vec3 eye = center + 27.0 * vec3(sin(yaw) * cos(pitch), sin(pitch), cos(yaw) * cos(pitch));
    vec3 front = normalize(center - eye);
    vec3 right = normalize(cross(front, vec3(0.0, 1.0, 0.0)));
    vec3 up = cross(right, front);
    canvas.x += 0.16;
    vec3 ray = normalize(front + view.orbit.z * (canvas.x * right + canvas.y * up));
    vec3 inv_ray = mix(vec3(-1.0), vec3(1.0), greaterThanEqual(ray, vec3(0.0))) /
                   max(abs(ray), vec3(0.0001));
    vec2 back = (eye + ray * ((-0.48 - eye.z) * inv_ray.z)).xy;
    vec2 edge = min(back, vec2(board) - back);
    if (min(edge.x, edge.y) < -0.24) {
        out_color = vec4(background, 1.0);
        return;
    }
    vec2 grid = abs(fract(back) - 0.5);
    float line = smoothstep(0.465, 0.5, max(grid.x, grid.y));
    vec3 color = mix(vec3(0.025, 0.046, 0.065), vec3(0.08, 0.18, 0.23), line);
    if (min(edge.x, edge.y) < 0.0)
        color = vec3(0.18, 0.52, 0.62);
    float closest = (-0.48 - eye.z) * inv_ray.z;
    ivec2 start = ivec2(floor(back));

    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            ivec2 cell = start + ivec2(x, y);
            if (any(lessThan(cell, ivec2(0))) || any(greaterThanEqual(cell, board)))
                continue;
            vec4 state = texelFetch(cells, ivec2(cell.x, board.y - 1 - cell.y), 0);
            if (state.a == 0.0)
                continue;
            bool guide = state.a < 0.7;
            vec3 normal;
            vec3 block = vec3(vec2(cell) + 0.5, guide ? -0.29 : 0.0);
            float hit = intersect_block(eye, inv_ray, block,
                                        vec3(0.454, 0.454, guide ? 0.07 : 0.37), normal);
            if (hit >= closest)
                continue;
            vec3 local = abs(eye + hit * ray - block);
            vec2 face = abs(normal.z) > 0.5 ? local.xy
                      : abs(normal.y) > 0.5 ? local.xz : local.yz;
            float rim = smoothstep(0.30, 0.44, max(face.x, face.y));
            if (guide && rim < 0.72 && normal.z > 0.5)
                continue;
            closest = hit;
            float shade = 0.47 + 0.53 * max(0.0, dot(normal, light));
            color = state.rgb * shade * (guide ? 0.66 : 1.0);
            color = mix(color, state.rgb * 0.35 + vec3(0.24), rim * (guide ? 0.45 : 0.72));
        }
    }
    out_color = vec4(color, 1.0);
}
