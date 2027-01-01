#version 440
layout(location = 0) in vec2 p;
layout(location = 0) out vec4 result;
layout(std140, binding = 0) uniform Block {  // see shape.vert
  mat4 correction;
  vec4 canvas;
  vec4 place;
  vec4 colour;
  vec4 second_colour;
  vec4 outline_colour;
  vec4 more;
  vec4 directions;
  ivec4 options;
  vec4 corners[10];
};

float to_rectangle(vec2 h) {
  float r = more.x;
  vec2 q = abs(p) - h + r;
  return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float to_ellipse(vec2 h) {
  float k = length(p / h);
  float slope = length(p / (h * h));
  if (slope < 1e-6) return -min(h.x, h.y);
  return (k - 1.0) * k / slope;
}

float to_polygon() {
  float nearest = 1e12;
  float side = 1.0;
  for (int i = 0, j = options.y - 1; i < options.y; j = i, ++i) {
    vec2 a = corners[i].xy;
    vec2 b = corners[j].xy;
    vec2 edge = b - a;
    vec2 from = p - a;
    vec2 off = from - edge * clamp(dot(from, edge) / dot(edge, edge), 0.0, 1.0);
    nearest = min(nearest, dot(off, off));
    if ((a.y > p.y) != (b.y > p.y) && p.x < edge.x * (p.y - a.y) / edge.y + a.x) side = -side;
  }
  return side * sqrt(nearest);
}

void main() {
  vec2 h = place.zw;
  float pixels = more.z;  // not fwidth(d), which jumps at the middle line of a flat ellipse
  float d = options.x == 0 ? to_rectangle(h) : options.x == 1 ? to_ellipse(h) : to_polygon();
  float cover = clamp(0.5 - d * pixels, 0.0, 1.0);

  vec2 across = p / (2.0 * h);
  vec2 reveal = directions.zw;
  if (more.w < 1.0 && reveal != vec2(0.0)) {
    float left = more.w - (dot(across, reveal) + 0.5);  // of its length
    cover *= clamp(0.5 + left * 2.0 * dot(abs(reveal), h) * pixels, 0.0, 1.0);
  }

  vec3 fill = colour.rgb;
  if (options.w != 0) {
    vec2 v = directions.xy;
    fill = mix(fill, second_colour.rgb,
               clamp(dot(across, v) / (abs(v.x) + abs(v.y)) + 0.5, 0.0, 1.0));
  }
  float outline = more.y > 0.0 ? clamp(0.5 + (d + more.y) * pixels, 0.0, 1.0) : 0.0;
  vec4 inside = options.z != 0 ? vec4(fill, 1.0) : vec4(0.0);
  result = mix(inside, vec4(outline_colour.rgb, 1.0), outline) * cover * colour.a;
}
