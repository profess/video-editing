#version 440
// Its colours are multiplied by their opacity already.
layout(location = 0) in vec2 at;
layout(location = 0) out vec4 colour;
layout(binding = 1) uniform sampler2D image;
void main() { colour = texture(image, at); }
