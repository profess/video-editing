// The matrix that turns a picture's stored values into colours.
#pragma once

#include <array>

#include "engine/video/picture.hpp"

namespace editor {

/// Column by column, for (luma, blue difference, red difference, 1) as the GPU reads them: values
/// from 0 to 1. With 10 bits the stored value sits in the upper bits of 16.
std::array<float, 16> yuv_to_rgb(const Colour& colour, int bits);

}  // namespace editor
