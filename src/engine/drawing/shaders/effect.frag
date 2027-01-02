#version 440
#extension GL_GOOGLE_include_directive : enable
#include "distance.glsl"
// One pass of one effect (plan 21 §4.1), or of cutting out what the mask of the clip shows. Colours in the pictures are multiplied by their opacity.
layout(location = 0) in vec2 at;
layout(location = 0) out vec4 colour;
layout(std140, binding = 0) uniform Block {
  mat4 correction;
  vec4 canvas;  // target width and height in pixels, seconds of the source
  vec4 place;   // centre x, y, width, height of the clip's picture, in target pixels
  vec4 turn;    // cosine and sine of its rotation
  vec4 values;  // amount from -1 to 1, size from 0 to 1, angle in radians, hue in degrees
  ivec4 which;  // code of the effect, or 0 for cutting out; number of the pass
  // The mask of this pass (plan 28 §4.1). Lengths are target pixels along the picture's axes.
  vec4 area[8];       // middle, from the middle of the picture, and half the size
  vec4 area_more[8];  // cosine and sine of its own turn, corner radius, 1 for an ellipse
  vec4 mask;          // number of areas or -1 for a person, width of the soft edge, inverted,
                      // whether there is a mask
  vec4 part;          // of the file's picture: left, top, width, height; negative if it is flipped
};
layout(binding = 1) uniform sampler2D picture;  // from the pass before
layout(binding = 2) uniform sampler2D before;   // from before this effect, where it needs that
layout(binding = 3) uniform sampler2D person;   // luma of the outline of the persons, upright

const float kPi = 3.14159265358979;

float amount() { return values.x; }
float size() { return values.y; }

// --- places ---
// Offsets are target pixels from the middle of the clip's picture, along its own axes.

vec2 to_picture(vec2 v) { return vec2(v.x * turn.x + v.y * turn.y, v.y * turn.x - v.x * turn.y); }
vec2 to_screen(vec2 v) { return vec2(v.x * turn.x - v.y * turn.y, v.x * turn.y + v.y * turn.x); }
vec2 offset() { return to_picture(at * canvas.xy - place.xy); }
/// The pixel's place in the picture, from 0 to 1.
vec2 inside() { return offset() / place.zw + 0.5; }
/// Along the effect's angle, on the screen.
vec2 direction() { return to_screen(vec2(cos(values.z), sin(values.z))); }

/// The pixel moved by `by` target pixels on the screen.
vec4 near(vec2 by) { return textureLod(picture, at + by / canvas.xy, 0.0); }
vec4 at_offset(vec2 o) { return textureLod(picture, (place.xy + to_screen(o)) / canvas.xy, 0.0); }

// --- colours ---

float brightness(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }
vec3 plain(vec4 c) { return c.a > 0.0 ? c.rgb / c.a : vec3(0.0); }
vec4 with_colour(vec3 c, float opacity) { return vec4(clamp(c, 0.0, 1.0) * opacity, opacity); }

vec3 full_colour(float degrees) {
  vec3 k = mod(vec3(5.0, 3.0, 1.0) + degrees / 60.0, 6.0);
  return 1.0 - clamp(min(k, 4.0 - k), 0.0, 1.0);
}

float hue_of(vec3 c) {
  float most = max(c.r, max(c.g, c.b));
  float range = most - min(c.r, min(c.g, c.b));
  if (range <= 0.0) return 0.0;
  float sixth = most == c.r   ? mod((c.g - c.b) / range, 6.0)
                : most == c.g ? (c.b - c.r) / range + 2.0
                              : (c.r - c.g) / range + 4.0;
  return sixth * 60.0;
}

// --- random numbers ---

/// The end of MurmurHash3, as in src/playback/shake.cpp.
uint scatter(uint v) {
  v ^= v >> 16;
  v *= 0x85EBCA6Bu;
  v ^= v >> 13;
  v *= 0xC2B2AE35u;
  return v ^ (v >> 16);
}
/// From 0 to 1.
float random(int a, int b, int c) {
  uint v = scatter(uint(a) + 0x9E3779B1u);
  v = scatter(v ^ (uint(b) * 0x632BE5ABu));
  v = scatter(v ^ (uint(c) * 0x9E3779B1u));
  return float(v >> 8) / 16777215.0;
}
/// A little more, so that a frame right on a step isn't rounded to the one before.
int time_step(float per_second) { return int(floor(canvas.z * per_second + 0.01)); }

// --- colour effects ---

vec3 toned(vec3 c, float weight) {
  float a = amount();
  return c + a * weight * 0.5 * (a > 0.0 ? 1.0 - c : c);
}

vec3 split_tone(vec3 c, float l) {
  vec3 bright = full_colour(values.w);
  vec3 dark = full_colour(values.w + 180.0);
  bright -= brightness(bright);
  dark -= brightness(dark);
  return c + 0.35 * amount() * mix(dark, bright, smoothstep(0.0, 1.0, l));
}

vec3 keep_colour(vec3 c, float l, float strength) {
  float distance = abs(hue_of(c) - values.w);
  distance = min(distance, 360.0 - distance);
  float range = 180.0 * size();
  float keep = (1.0 - smoothstep(range, range + 15.0, distance)) * smoothstep(0.05, 0.15, strength);
  return mix(c, mix(vec3(l), c, keep), amount());
}

vec3 vignette(vec3 c) {
  float d = length(2.0 * inside() - 1.0) / sqrt(2.0);
  return c * (1.0 - amount() * smoothstep(1.0 - size(), 1.0, d));
}

vec3 grain(vec3 c, float l) {
  ivec2 cell = ivec2(floor(inside() * place.zw / ((0.001 + 0.004 * size()) * place.w)));
  float n = random(cell.x, cell.y, time_step(24.0)) * 2.0 - 1.0;
  return c + 0.25 * amount() * n * (1.0 - 0.5 * abs(2.0 * l - 1.0));
}

vec3 scan_lines(vec3 c) {
  float period = 0.004 + 0.016 * size();
  return c * (1.0 - 0.25 * amount() * (1.0 + cos(2.0 * kPi * inside().y / period)));
}

vec4 change_colour() {
  vec4 stored = near(vec2(0.0));
  if (stored.a <= 0.0) return vec4(0.0);
  vec3 c = plain(stored);
  float a = amount();
  float l = brightness(c);
  float strength = max(c.r, max(c.g, c.b)) - min(c.r, min(c.g, c.b));
  switch (which.x) {
    case 1: c *= exp2(2.0 * a / 2.2); break;
    case 2: c *= vec3(1.0 + 0.1 * a, 1.0 - 0.2 * a, 1.0 + 0.1 * a); break;
    case 3: c = toned(c, smoothstep(0.4, 1.0, l)); break;
    case 4: c = toned(c, 1.0 - smoothstep(0.0, 0.6, l)); break;
    case 5: c = mix(vec3(l), c, 1.0 + a * (1.0 - strength)); break;
    case 6: c = c * (1.0 - 0.25 * a) + 0.2 * a; break;
    case 7: c = mix(c, l * (1.0 + full_colour(values.w)) / 2.0, a); break;
    case 8: c = split_tone(c, l); break;
    case 9: c = keep_colour(c, l, strength); break;
    case 10: c = mix(c, 1.0 - c, a); break;
    case 11: {
      float n = floor(32.0 - 30.0 * a + 0.5);
      c = min(vec3(1.0), floor(c * n) / (n - 1.0));
      break;
    }
    case 17: c = vignette(c); break;
    case 18: c = grain(c, l); break;
    case 22: c = scan_lines(c); break;
  }
  return with_colour(c, stored.a);
}

// --- effects with several samples ---

/// Only the bright parts, for glow.
vec4 shining(vec4 c) { return c * smoothstep(0.5, 0.9, brightness(plain(c))); }

/// One direction of a Gaussian blur over `radius` pixels.
vec4 gaussian(vec2 along, float radius, bool only_bright) {
  int n = int(clamp(ceil(radius / 2.0), 1.0, 40.0));
  vec4 sum = vec4(0.0);
  float total = 0.0;
  for (int i = -n; i <= n; ++i) {
    float part = float(i) / float(n);
    float weight = exp(-4.5 * part * part);
    vec4 c = near(along * part * radius);
    sum += weight * (only_bright ? shining(c) : c);
    total += weight;
  }
  return sum / total;
}

vec4 glow() {
  if (which.y < 2) {
    float radius = min(0.2 * size() * place.w, 0.1 * canvas.y);
    return gaussian(which.y == 0 ? vec2(1.0, 0.0) : vec2(0.0, 1.0), radius, which.y == 0);
  }
  vec4 p = textureLod(before, at, 0.0);
  vec3 g = min(vec3(1.0), 1.5 * amount() * near(vec2(0.0)).rgb);
  return vec4(p.rgb + g * (1.0 - p.rgb), p.a + (1.0 - p.a) * max(g.r, max(g.g, g.b)));
}

vec4 motion_blur() {
  vec2 line = direction() * 0.2 * amount() * place.w;
  vec4 sum = vec4(0.0);
  for (int i = 0; i < 33; ++i) sum += near(line * (float(i) / 32.0 - 0.5));
  return sum / 33.0;
}

vec4 zoom_blur() {
  vec2 way = (place.xy - at * canvas.xy) * 0.4 * amount();
  vec4 sum = vec4(0.0);
  for (int i = 0; i < 33; ++i) sum += near(way * float(i) / 32.0);
  return sum / 33.0;
}

/// A neighbour's colour; the pixel's own where there is no picture. Averaging the multiplied
/// colours would draw a line around a small picture.
vec3 neighbour(float x, float y, vec3 own) {
  vec4 c = near(vec2(x, y) * max(1.0, place.w / 1080.0));
  return c.a > 0.0 ? c.rgb / c.a : own;
}

vec4 sharpen() {
  vec4 stored = near(vec2(0.0));
  vec3 c = plain(stored);
  vec3 sum = vec3(0.0);
  for (int y = -1; y <= 1; ++y) {
    for (int x = -1; x <= 1; ++x) {
      if (x != 0 || y != 0) sum += neighbour(float(x), float(y), c);
    }
  }
  return with_colour(c + 1.5 * amount() * (c - sum / 8.0), stored.a);
}

vec4 edges() {
  vec4 stored = near(vec2(0.0));
  vec3 c = plain(stored);
  vec2 slope = vec2(0.0);
  for (int y = -1; y <= 1; ++y) {
    for (int x = -1; x <= 1; ++x) {
      if (x == 0 && y == 0) continue;
      float l = brightness(neighbour(float(x), float(y), c));
      slope += l * vec2(float(x * (2 - abs(y))), float(y * (2 - abs(x))));
    }
  }
  return with_colour(mix(c, vec3(min(1.0, 1.5 * length(slope))), amount()), stored.a);
}

vec4 pixelate() {
  float side = max(1.0, 0.1 * amount() * place.w);
  vec2 corner = floor(offset() / side);
  vec4 sum = vec4(0.0);
  for (int y = 0; y < 4; ++y) {
    for (int x = 0; x < 4; ++x) {
      sum += at_offset((corner + (vec2(float(x), float(y)) + 0.5) / 4.0) * side);
    }
  }
  return sum / 16.0;
}

vec4 mirror() {
  vec2 o = offset();
  vec2 across = vec2(cos(values.z), sin(values.z));
  return at_offset(o - 2.0 * max(0.0, dot(o, across)) * across);
}

vec4 rgb_split(vec2 from, vec2 by) {
  vec4 red = near(from - by);
  vec4 green = near(from);
  vec4 blue = near(from + by);
  return vec4(red.r, green.g, blue.b, max(red.a, max(green.a, blue.a)));
}

vec4 glitch() {
  int step = time_step(12.0);
  int band = int(clamp(floor(inside().y * 24.0), 0.0, 23.0));
  float moved = 0.0;
  if (random(band, step, 0) < 0.35 * amount()) {
    moved = (random(band, step, 1) * 2.0 - 1.0) * 0.15 * amount() * place.z;
  }
  return rgb_split(to_screen(vec2(moved, 0.0)), to_screen(vec2(0.02 * amount() * place.w, 0.0)));
}

vec4 wave() {
  float phase = inside().y / (0.05 + 0.45 * size()) + canvas.z / 2.0;
  return near(to_screen(vec2(0.03 * amount() * place.w * sin(2.0 * kPi * phase), 0.0)));
}

/// Takes a colour out, and what it shines onto the rest (plan 28 §4.3).
vec4 chroma_key() {
  vec4 stored = near(vec2(0.0));
  vec3 c = plain(stored);
  float y = brightness(c);
  vec3 key = full_colour(values.w);
  vec2 towards = normalize((key.br - brightness(key)) / vec2(1.8556, 1.5748));
  vec2 difference = (c.br - y) / vec2(1.8556, 1.5748);
  float along = dot(difference, towards);
  float across = abs(difference.x * towards.y - difference.y * towards.x);
  float extra = max(0.0, along - across);
  float share = extra / max(max(c.r, max(c.g, c.b)), 0.05);
  float from = 0.02 + 0.3 * (1.0 - amount());
  float opacity = 1.0 - smoothstep(from, from + 0.01 + 0.25 * size(), share);
  vec2 rest = difference - towards * extra;
  float red = y + 1.5748 * rest.y;
  float blue = y + 1.8556 * rest.x;
  float green = (y - 0.2126 * red - 0.0722 * blue) / 0.7152;
  return with_colour(vec3(red, green, blue), stored.a * opacity);
}

vec4 luma_key() {
  vec4 stored = near(vec2(0.0));
  float l = brightness(plain(stored));
  float a = amount();
  float middle = a > 0.0 ? a : 1.0 + a;
  float bright = smoothstep(middle - size() / 2.0, middle + size() / 2.0 + 0.001, l);
  return stored * (a > 0.0 ? bright : 1.0 - bright);
}

/// How much of this pixel is a person.
float of_person() {
  vec2 p = part.xy + inside() * part.zw;
  if (any(lessThan(p, vec2(0.0))) || any(greaterThan(p, vec2(1.0)))) return 0.0;
  float v = (textureLod(person, p, 0.0).r * 255.0 - 16.0) / 219.0;
  return smoothstep(0.3, 0.7, v);
}

/// How much of the mask's inside this pixel is.
float masked() {
  float most = mask.x < 0.0 ? of_person() : 0.0;
  for (int i = 0; i < int(mask.x); ++i) {
    vec2 from = offset() - area[i].xy;
    vec2 turned = area_more[i].xy;
    vec2 p = vec2(from.x * turned.x + from.y * turned.y, from.y * turned.x - from.x * turned.y);
    float d = area_more[i].w > 0.5 ? to_ellipse(p, area[i].zw)
                                   : to_rectangle(p, area[i].zw, area_more[i].z);
    most = max(most, clamp(0.5 - d / mask.y, 0.0, 1.0));
  }
  return mask.z > 0.5 ? 1.0 - most : most;
}

void main() {
  if (which.x == 0) {
    colour = near(vec2(0.0)) * masked();
    return;
  }
  switch (which.x) {
    case 12:
      colour = gaussian(which.y == 0 ? vec2(1.0, 0.0) : vec2(0.0, 1.0),
                        min(0.1 * amount() * place.w, 0.1 * canvas.y), false);
      break;
    case 13: colour = motion_blur(); break;
    case 14: colour = zoom_blur(); break;
    case 15: colour = sharpen(); break;
    case 16: colour = glow(); break;
    case 19: colour = pixelate(); break;
    case 20: colour = mirror(); break;
    case 21: colour = rgb_split(vec2(0.0), direction() * 0.05 * amount() * place.w); break;
    case 23: colour = glitch(); break;
    case 24: colour = edges(); break;
    case 25: colour = wave(); break;
    case 26: colour = chroma_key(); break;
    case 27: colour = luma_key(); break;
    default: colour = change_colour();
  }
  if (mask.w > 0.5) colour = mix(textureLod(before, at, 0.0), colour, masked());
}
