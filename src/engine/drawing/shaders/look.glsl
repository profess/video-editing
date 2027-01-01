// What videos and stills share: a clip's look, and soft edges of a turned picture.

// `look`: brightness, contrast, saturation, warmth.
vec3 with_look(vec3 rgb, vec4 look) {
  rgb *= 1.0 + look.x;
  rgb = (rgb - 0.5) * (1.0 + look.y) + 0.5;
  rgb = mix(vec3(dot(rgb, vec3(0.2126, 0.7152, 0.0722))), rgb, 1.0 + look.z);
  rgb *= vec3(1.0 + 0.2 * look.w, 1.0, 1.0 - 0.2 * look.w);
  return clamp(rgb, 0.0, 1.0);
}

// How much of a pixel the picture covers. `corner` is the position in it, 0 to 1.
float soft_edge(vec2 corner) {
  vec2 inside = min(corner, 1.0 - corner) / fwidth(corner);  // pixels to the nearest edge
  return clamp(min(inside.x, inside.y) + 0.5, 0.0, 1.0);
}
