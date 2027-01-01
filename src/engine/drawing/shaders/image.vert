#version 440
// An image in its place, as in video.vert.
layout(location = 0) out vec2 at;
layout(std140, binding = 0) uniform Block {
  mat4 correction;
  vec4 place;
  vec4 more;  // opacity; width and height of the canvas
  vec4 turn;  // cosine, sine; the point in the middle, as a part of the canvas
};
void main() {
  at = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1);
  vec2 position = place.xy + at * place.zw;
  vec2 size = more.yz;  // so that the turn doesn't distort a canvas that isn't square
  vec2 from = (position - turn.zw) * size;
  position = turn.zw + vec2(from.x * turn.x - from.y * turn.y,
                            from.x * turn.y + from.y * turn.x) / size;
  gl_Position = correction * vec4(position.x * 2.0 - 1.0, 1.0 - position.y * 2.0, 0.0, 1.0);
}
