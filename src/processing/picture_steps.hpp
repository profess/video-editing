// What the steps of making a picture hand on, and what they share.
#pragma once

#include <cstdint>
#include <functional>

#include "media/pixel_buffer.hpp"
#include "processing/made_writer.hpp"

namespace editor {

struct MadePicture {
  PixelBuffer pixels;
  std::int64_t us = 0;
  /// The first picture of another shot.
  bool is_cut = false;
};

/// Whether `scdet` found a cut right before this frame.
bool is_cut(const AVFrame& frame);

/// Says on the buffer how its colours are stored, for Core Image and VideoToolbox. Without tags it
/// goes by the size, as the preview does.
void tag_colours(const PixelBuffer& buffer, const PictureFormat& format);

}  // namespace editor
