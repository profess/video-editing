#version 440
// A full-screen quad. `turn` maps the shown position to the position in the stored picture.
layout(location = 0) out vec2 at;
layout(std140, binding = 0) uniform Block {
  mat4 correction;
  mat4 to_rgb;
  mat4 turn;
  ivec4 options;  // transfer
};
void main() {
  vec2 corner = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1);
  at = (turn * vec4(corner, 0.0, 1.0)).xy;
  gl_Position = correction * vec4(corner.x * 2.0 - 1.0, 1.0 - corner.y * 2.0, 0.0, 1.0);
}
