#version 440
// Mixes the two pictures of a transition (plan 27 §4.1). Colours are multiplied by their opacity.
layout(location = 0) in vec2 at;
layout(location = 0) out vec4 colour;
layout(std140, binding = 0) uniform Block {
  mat4 correction;
  vec4 canvas;   // width and height, progress from 0 to 1
  vec4 along;    // cosine and sine of the angle
  vec4 opacity;  // of the clip before, and of the one after
  ivec4 which;   // code of the transition
};
layout(binding = 1) uniform sampler2D before;
layout(binding = 2) uniform sampler2D after;

const float kPi = 3.14159265358979;

float progress() { return canvas.z; }

// --- pictures ---

/// Nothing outside of the canvas.
float inside(vec2 u) {
  vec2 within = step(vec2(0.0), u) * step(u, vec2(1.0));
  return within.x * within.y;
}
vec4 old_picture(vec2 u) { return textureLod(before, u, 0.0) * opacity.x * inside(u); }
vec4 new_picture(vec2 u) { return textureLod(after, u, 0.0) * opacity.y * inside(u); }

vec2 mirrored(vec2 u) { return 1.0 - abs(mod(u, 2.0) - 1.0); }

// --- wipes: from 0, where the new picture comes first, to 1 ---

float wipe_order(vec2 u) {
  return dot(u - 0.5, along.xy) / (abs(along.x) + abs(along.y)) + 0.5;
}

float clock_order(vec2 u) {
  vec2 from = (u - 0.5) * canvas.xy;
  return fract(atan(from.x, -from.y) / (2.0 * kPi));
}

/// The end of MurmurHash3, as in effect.frag.
uint scatter(uint v) {
  v ^= v >> 16;
  v *= 0x85EBCA6Bu;
  v ^= v >> 13;
  v *= 0xC2B2AE35u;
  return v ^ (v >> 16);
}
float random(ivec2 cell, int layer) {
  uint v = scatter(uint(cell.x) + 0x9E3779B1u);
  v = scatter(v ^ (uint(cell.y) * 0x632BE5ABu));
  v = scatter(v ^ (uint(layer) * 0x9E3779B1u));
  return float(v >> 8) / 16777215.0;
}

/// Smooth noise with so many cells across the width.
float noise(vec2 u, float cells, int layer) {
  vec2 place = u * vec2(cells, cells * canvas.y / canvas.x);
  ivec2 cell = ivec2(floor(place));
  vec2 part = smoothstep(vec2(0.0), vec2(1.0), fract(place));
  float top = mix(random(cell, layer), random(cell + ivec2(1, 0), layer), part.x);
  float bottom = mix(random(cell + ivec2(0, 1), layer), random(cell + ivec2(1, 1), layer), part.x);
  return mix(top, bottom, part.y);
}

float cloud_order(vec2 u) {
  float n = (4.0 * noise(u, 6.0, 0) + 2.0 * noise(u, 12.0, 1) + noise(u, 24.0, 2)) / 7.0;
  return clamp((n - 0.25) / 0.5, 0.0, 1.0);
}

vec4 wipe(float order, float soft) {
  float edge = progress() * (1.0 + soft);
  return mix(old_picture(at), new_picture(at), 1.0 - smoothstep(edge - soft, edge, order));
}

// --- movements ---

vec4 pushed(vec2 u) {
  return old_picture(u - along.xy * progress()) +
         new_picture(u + along.xy * (1.0 - progress())) *
             (1.0 - inside(u - along.xy * progress()));
}

vec4 whip() {
  float reach = 0.25 * sin(kPi * progress());
  vec4 sum = vec4(0.0);
  for (int i = 0; i < 17; ++i) sum += pushed(at + along.xy * reach * (float(i) / 16.0 - 0.5));
  return sum / 17.0;
}

vec4 zoomed(float old_size, float new_size) {
  vec4 a = old_picture(mirrored((at - 0.5) / old_size + 0.5));
  vec4 b = new_picture(mirrored((at - 0.5) / new_size + 0.5));
  return mix(a, b, smoothstep(0.35, 0.65, progress()));
}

/// Where the pixel comes from in a picture that is turned clockwise about the middle.
vec2 turned(float degrees) {
  float angle = radians(degrees);
  vec2 v = (at - 0.5) * canvas.xy;
  vec2 back = vec2(v.x * cos(angle) + v.y * sin(angle), v.y * cos(angle) - v.x * sin(angle));
  return mirrored(back / canvas.xy + 0.5);
}

vec4 spin() {
  float p = progress();
  return mix(old_picture(turned(90.0 * p)), new_picture(turned(-90.0 * (1.0 - p))),
             smoothstep(0.4, 0.6, p));
}

// --- light ---

vec3 plain(vec4 c) { return c.a > 0.0 ? c.rgb / c.a : vec3(0.0); }

/// Mixed as light and not as stored values.
vec4 film_dissolve() {
  vec4 a = old_picture(at) * (1.0 - progress());
  vec4 b = new_picture(at) * progress();
  float together = a.a + b.a;
  if (together <= 0.0) return vec4(0.0);
  vec3 light = (a.a * pow(plain(a), vec3(2.4)) + b.a * pow(plain(b), vec3(2.4))) / together;
  return vec4(pow(light, vec3(1.0 / 2.4)) * together, together);
}

vec4 flash() {
  float p = progress();
  vec4 c = mix(old_picture(at), new_picture(at), smoothstep(0.45, 0.55, p));
  float white = 1.0 - abs(2.0 * p - 1.0);
  return vec4(min(vec3(1.0), plain(c) + white * white) * c.a, c.a);
}

void main() {
  float p = progress();
  switch (which.x) {
    case 1: colour = wipe(wipe_order(at), 0.02); break;
    case 2: colour = wipe(clock_order(at), 0.02); break;
    case 3: colour = wipe(2.0 * abs(wipe_order(at) - 0.5), 0.02); break;
    case 4: colour = wipe(length((at - 0.5) * canvas.xy) / (0.5 * length(canvas.xy)), 0.02); break;
    case 5: colour = wipe(fract(10.0 * wipe_order(at)), 0.02); break;
    case 6: colour = wipe(cloud_order(at), 0.15); break;
    case 7: colour = pushed(at); break;
    case 8: {
      vec4 b = new_picture(at + along.xy * (1.0 - p));
      colour = b + old_picture(at) * (1.0 - b.a);
      break;
    }
    case 9: colour = whip(); break;
    case 10: colour = zoomed(1.0 + p, 0.6 + 0.4 * p); break;
    case 11: colour = zoomed(1.0 - 0.4 * p, 2.0 - p); break;
    case 12: colour = spin(); break;
    case 13: colour = film_dissolve(); break;
    default: colour = flash();
  }
}
