#include "engine/drawing/colour.hpp"

namespace editor {

std::array<float, 16> yuv_to_rgb(const Colour& colour, int bits) {
  double red = 0.2126;
  double blue = 0.0722;
  if (colour.matrix == Colour::Matrix::bt601) {
    red = 0.299;
    blue = 0.114;
  } else if (colour.matrix == Colour::Matrix::bt2020) {
    red = 0.2627;
    blue = 0.0593;
  }
  const double green = 1 - red - blue;

  // What the GPU reads for one step of the 8-bit scale, in which the ranges are defined.
  const double step = bits > 8 ? 256.0 / 65535 : 1.0 / 255;
  const double black = colour.full_range ? 0 : 16 * step;
  const double top = bits > 8 ? 1023.0 * 64 / 65535 : 1.0;  // the largest stored value
  const double luma = 1 / (colour.full_range ? top : 219 * step);
  const double chroma = 1 / (colour.full_range ? top : 224 * step);
  const double middle = 128 * step;

  const double red_v = 2 * (1 - red) * chroma;
  const double blue_u = 2 * (1 - blue) * chroma;
  const double green_u = -blue_u * blue / green;
  const double green_v = -red_v * red / green;
  const double base = -black * luma;
  const auto f = [](double value) { return static_cast<float>(value); };
  return {f(luma),
          f(luma),
          f(luma),
          0,  //
          0,
          f(green_u),
          f(blue_u),
          0,  //
          f(red_v),
          f(green_v),
          0,
          0,  //
          f(base - middle * red_v),
          f(base - middle * (green_u + green_v)),
          f(base - middle * blue_u),
          1};
}

}  // namespace editor
