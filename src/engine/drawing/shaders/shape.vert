#version 440
// The rectangle around a shape, with room for its soft edge.
layout(location = 0) out vec2 p;  // from its middle, in its own axes, in canvas pixels
layout(std140, binding = 0) uniform Block {
  mat4 correction;
  vec4 canvas;  // width and height; cosine and sine of the turn
  vec4 place;   // its middle and half its size, in canvas pixels
  vec4 colour;  // and opacity
  vec4 second_colour;
  vec4 outline_colour;
  vec4 more;      // corner radius and outline in canvas pixels; drawn pixels per canvas pixel; how
                  // much is revealed
  vec4 directions;  // of the gradient; of the reveal, 0 for none
  ivec4 options;    // kind, number of corners, filled, gradient
  vec4 corners[10];
};
void main() {
  vec2 corner = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1) * 2.0 - 1.0;
  p = corner * (place.zw + 2.0 / more.z);
  vec2 position = place.xy + vec2(p.x * canvas.z - p.y * canvas.w, p.x * canvas.w + p.y * canvas.z);
  position /= canvas.xy;
  gl_Position = correction * vec4(position.x * 2.0 - 1.0, 1.0 - position.y * 2.0, 0.0, 1.0);
}
