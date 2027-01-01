#version 440
#extension GL_GOOGLE_include_directive : enable
#include "look.glsl"
// A picture from a file, its colours multiplied by their opacity. In its place by video.vert.
layout(location = 0) in vec2 at;
layout(location = 1) in vec2 corner;
layout(location = 0) out vec4 colour;
layout(std140, binding = 0) uniform Block {
  mat4 correction;
  mat4 to_rgb;  // unused
  mat4 turn;
  vec4 place;
  vec4 source;
  vec4 canvas;
  vec4 more;  // opacity, soft edges
  vec4 look;
  ivec4 options;  // unused
};
layout(binding = 1) uniform sampler2D picture;

void main() {
  vec4 stored = texture(picture, at);
  vec3 rgb = with_look(stored.rgb / max(stored.a, 1.0 / 1024.0), look);
  float opacity = stored.a * more.x;
  if (more.y != 0.0) opacity *= soft_edge(corner);
  colour = vec4(rgb * opacity, opacity);
}
