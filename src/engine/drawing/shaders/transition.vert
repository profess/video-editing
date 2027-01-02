#version 440
// Fills the whole target.
layout(location = 0) out vec2 at;
layout(std140, binding = 0) uniform Block {
  mat4 correction;
  vec4 canvas;
  vec4 along;
  vec4 opacity;
  ivec4 which;
};
void main() {
  at = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1);
  gl_Position = correction * vec4(at.x * 2.0 - 1.0, 1.0 - at.y * 2.0, 0.0, 1.0);
}
