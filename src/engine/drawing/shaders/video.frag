#version 440
// Stored luma and chroma to colours for an SDR (BT.709) picture.
layout(location = 0) in vec2 at;
layout(location = 1) in vec2 corner;
layout(location = 0) out vec4 colour;
layout(std140, binding = 0) uniform Block {
  mat4 correction;
  mat4 to_rgb;
  mat4 turn;
  vec4 place;
  vec4 source;
  vec4 canvas;
  vec4 more;  // opacity, soft edges
  vec4 look;  // brightness, contrast, saturation, warmth
  ivec4 options;
};
layout(binding = 1) uniform sampler2D luma;
layout(binding = 2) uniform sampler2D chroma;

const float kPeak = 1000.0;  // nits that HDR material is assumed to reach
const float kWhite = 203.0;  // nits shown as SDR white

const float m1 = 0.1593017578125;
const float m2 = 78.84375;
const float c1 = 0.8359375;
const float c2 = 18.8515625;
const float c3 = 18.6875;

vec3 pq_to_nits(vec3 v) {
  vec3 p = pow(max(v, 0.0), vec3(1.0 / m2));
  return 10000.0 * pow(max(p - c1, 0.0) / (c2 - c3 * p), vec3(1.0 / m1));
}

float nits_to_pq(float nits) {
  float p = pow(max(nits, 0.0) / 10000.0, m1);
  return pow((c1 + c2 * p) / (1.0 + c3 * p), m2);
}

vec3 hlg_to_nits(vec3 v) {
  const float a = 0.17883277;
  const float b = 0.28466892;
  const float c = 0.55991073;
  vec3 scene = mix(v * v / 3.0, (exp((v - c) / a) + b) / 12.0, step(0.5, v));
  float bright = dot(scene, vec3(0.2627, 0.6780, 0.0593));
  return kPeak * pow(max(bright, 1e-6), 0.2) * scene;
}

// The BT.2390 curve: leaves dark parts alone and bends bright ones into the smaller range.
float bend(float nits) {
  float top = nits_to_pq(kPeak);
  float e = nits_to_pq(nits) / top;
  float limit = nits_to_pq(kWhite) / top;
  float knee = 1.5 * limit - 0.5;
  if (e > knee) {
    float t = min((e - knee) / (1.0 - knee), 1.0);
    float t2 = t * t;
    float t3 = t2 * t;
    e = (2.0 * t3 - 3.0 * t2 + 1.0) * knee + (t3 - 2.0 * t2 + t) * (1.0 - knee) +
        (3.0 * t2 - 2.0 * t3) * limit;
  }
  return pq_to_nits(vec3(e * top)).r;
}

// Averages the stored pixels under one drawn pixel, so that a large file stays smooth when small.
vec3 stored() {
  vec2 across = dFdx(at);
  vec2 down = dFdy(at);
  vec2 size = vec2(textureSize(luma, 0));
  int n = clamp(int(ceil(max(length(across * size), length(down * size)) / 2.0)), 1, 4);
  vec3 sum = vec3(0.0);
  for (int y = 0; y < n; ++y) {
    for (int x = 0; x < n; ++x) {
      vec2 offset = (vec2(x, y) + 0.5) / float(n) - 0.5;
      vec2 place = at + across * offset.x + down * offset.y;
      sum += vec3(textureLod(luma, place, 0.0).r, textureLod(chroma, place, 0.0).rg);
    }
  }
  return sum / float(n * n);
}

void main() {
  vec3 yuv = stored();
  vec3 rgb = (to_rgb * vec4(yuv, 1.0)).rgb;
  if (options.x != 0) {
    vec3 nits = options.x == 1 ? hlg_to_nits(clamp(rgb, 0.0, 1.0)) : pq_to_nits(clamp(rgb, 0.0, 1.0));
    float brightest = max(max(nits.r, nits.g), max(nits.b, 1e-4));
    vec3 light = nits * (bend(min(brightest, kPeak)) / brightest) / kWhite;
    // BT.2020 to BT.709 colours.
    light = mat3(1.6605, -0.1246, -0.0182, -0.5876, 1.1329, -0.1006, -0.0728, -0.0083, 1.1187) * light;
    rgb = pow(clamp(light, 0.0, 1.0), vec3(1.0 / 2.4));
  }
  rgb *= 1.0 + look.x;
  rgb = (rgb - 0.5) * (1.0 + look.y) + 0.5;
  rgb = mix(vec3(dot(rgb, vec3(0.2126, 0.7152, 0.0722))), rgb, 1.0 + look.z);
  rgb *= vec3(1.0 + 0.2 * look.w, 1.0, 1.0 - 0.2 * look.w);
  float opacity = more.x;
  if (more.y != 0.0) {
    vec2 inside = min(corner, 1.0 - corner) / fwidth(corner);  // pixels to the nearest edge
    opacity *= clamp(min(inside.x, inside.y) + 0.5, 0.0, 1.0);
  }
  colour = vec4(clamp(rgb, 0.0, 1.0) * opacity, opacity);
}
