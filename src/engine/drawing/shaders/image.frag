#version 440
// Its colours are multiplied by their opacity already.
layout(location = 0) in vec2 at;
layout(location = 0) out vec4 colour;
layout(std140, binding = 0) uniform Block {
  mat4 correction;
  vec4 place;
  vec4 more;  // opacity
  vec4 turn;
};
layout(binding = 1) uniform sampler2D image;
void main() { colour = texture(image, at) * more.x; }
