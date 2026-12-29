#version 440
// A picture in its place. `turn` maps the shown position to the position in the stored picture.
layout(location = 0) out vec2 at;
layout(location = 1) out vec2 corner;  // the position in the drawn picture, 0 to 1
layout(std140, binding = 0) uniform Block {
  mat4 correction;
  mat4 to_rgb;
  mat4 turn;
  vec4 place;     // centre x, y, width, height in canvas pixels
  vec4 source;    // left, top, across, down: the part of the upright picture that is used
  vec4 canvas;    // width, height, cosine and sine of the clip's rotation
  vec4 more;      // opacity, soft edges
  vec4 look;      // brightness, contrast, saturation, warmth
  ivec4 options;  // transfer
};
void main() {
  corner = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1);
  at = (turn * vec4(source.xy + corner * source.zw, 0.0, 1.0)).xy;
  vec2 offset = (corner - 0.5) * place.zw;
  vec2 turned = vec2(offset.x * canvas.z - offset.y * canvas.w,
                     offset.x * canvas.w + offset.y * canvas.z);
  vec2 position = (place.xy + turned) / canvas.xy;
  gl_Position = correction * vec4(position.x * 2.0 - 1.0, 1.0 - position.y * 2.0, 0.0, 1.0);
}
