#version 450
// Scene uji sintetis: segitiga berwarna, diinstansiasi dalam grid.
layout(push_constant) uniform PC {
    vec4 p; // x = sudut (rad), y = rasio aspek (w/h), z = skala, w = jumlah kolom grid
} pc;
layout(location = 0) out vec3 vColor;

const vec2 POS[3] = vec2[](vec2(0.0, -0.8), vec2(0.7, 0.6), vec2(-0.7, 0.6));
const vec3 COL[3] = vec3[](vec3(1.0, 0.45, 0.05), vec3(0.1, 0.85, 0.95), vec3(0.95, 0.95, 1.0));

void main() {
    float cols = max(pc.p.w, 1.0);
    float a = pc.p.x + float(gl_InstanceIndex) * 0.37;
    mat2 r = mat2(cos(a), sin(a), -sin(a), cos(a));
    vec2 cell = vec2(mod(float(gl_InstanceIndex), cols), floor(float(gl_InstanceIndex) / cols));
    vec2 offset = cols > 1.0 ? ((cell + 0.5) / cols) * 2.0 - 1.0 : vec2(0.0);
    vec2 p = r * POS[gl_VertexIndex] * pc.p.z + offset;
    p.x /= pc.p.y;
    gl_Position = vec4(p, 0.0, 1.0);
    vColor = COL[gl_VertexIndex];
}
