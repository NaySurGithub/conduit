#version 450
layout(vertices = 3) out;
layout(location = 0) patch out vec4 patchData;
void main() {
    gl_out[gl_InvocationID].gl_Position = gl_in[gl_InvocationID].gl_Position;
    if (gl_InvocationID == 0) {
        patchData = gl_PatchVerticesIn == 3 ? vec4(1, 0, 0, -0.5) : vec4(0, 1, 0, 0.5);
        gl_TessLevelOuter[0] = 4.0;
        gl_TessLevelOuter[1] = 4.0;
        gl_TessLevelOuter[2] = 4.0;
        gl_TessLevelInner[0] = 4.0;
    }
}
