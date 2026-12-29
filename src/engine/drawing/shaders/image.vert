#version 440
// An image in its place, as in video.vert.
layout(location = 0) out vec2 at;
layout(std140, binding = 0) uniform Block {
  mat4 correction;
  vec4 place;
  vec4 more;  // opacity
};
void main() {
  at = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1);
  vec2 position = place.xy + at * place.zw;
  gl_Position = correction * vec4(position.x * 2.0 - 1.0, 1.0 - position.y * 2.0, 0.0, 1.0);
}
