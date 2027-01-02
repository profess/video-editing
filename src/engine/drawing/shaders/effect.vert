#version 440
// Fills the whole target. The fragments work out where they are in the clip's picture.
layout(location = 0) out vec2 at;
layout(std140, binding = 0) uniform Block {
  mat4 correction;
  vec4 canvas;
  vec4 place;
  vec4 turn;
  vec4 values;
  ivec4 which;
  vec4 area[8];
  vec4 area_more[8];
  vec4 mask;
  vec4 part;
};
void main() {
  at = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1);
  gl_Position = correction * vec4(at.x * 2.0 - 1.0, 1.0 - at.y * 2.0, 0.0, 1.0);
}
