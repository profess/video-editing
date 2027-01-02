// How far a point is from an edge, in pixels: below 0 inside. `p` counts from the middle of the
// form along its own axes, `h` is half its size. Shared by shapes and masks.

float to_rectangle(vec2 p, vec2 h, float corner) {
  vec2 q = abs(p) - h + corner;
  return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - corner;
}

float to_ellipse(vec2 p, vec2 h) {
  float k = length(p / h);
  float slope = length(p / (h * h));
  if (slope < 1e-6) return -min(h.x, h.y);
  return (k - 1.0) * k / slope;
}
