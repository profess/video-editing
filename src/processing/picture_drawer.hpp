// Draws a picture into a new buffer with the GPU, moved or in another pixel format. Changes no
// colours: numbers come out as they went in.
#pragma once

#include <CoreGraphics/CoreGraphics.h>

#include <memory>

#include "media/pixel_buffer.hpp"

namespace editor {

/// Not thread-safe. Throws MediaError.
class PictureDrawer {
 public:
  PictureDrawer();
  ~PictureDrawer();
  PictureDrawer(const PictureDrawer&) = delete;
  PictureDrawer& operator=(const PictureDrawer&) = delete;

  /// `move` is in pixels with the origin at the bottom left. Where the picture doesn't reach, its
  /// edge goes on. `source` needs the tags of `tag_colours`; the result has the same.
  PixelBuffer draw(const PixelBuffer& source, OSType format,
                   CGAffineTransform move = CGAffineTransformIdentity);

 private:
  struct State;
  std::unique_ptr<State> state_;
};

}  // namespace editor
