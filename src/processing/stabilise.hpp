// Calms a shaky picture (plan 29 §4.6): measures how the camera moves, then draws each picture
// moved against it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "processing/camera_path.hpp"
#include "processing/picture_drawer.hpp"

struct AVFrame;

namespace editor {

class CameraMeter {
 public:
  /// The pictures it wants.
  static constexpr const char* kFilters = "scale='min(960,iw)':-2,format=gray";

  void add(const AVFrame& frame, std::int64_t us);
  /// Throws MediaError if it can't be stabilised.
  CameraPath path(int percent) const;

 private:
  PixelBuffer last_;
  std::vector<Motion> motions_;
  double height_ = 1;
  std::int64_t first_us_ = 0;
  std::int64_t last_us_ = 0;
};

class Stabiliser {
 public:
  explicit Stabiliser(CameraPath path);
  /// The picture with this number, as they were measured.
  PixelBuffer draw(const PixelBuffer& picture, std::size_t index);

 private:
  CameraPath path_;
  PictureDrawer drawer_;
};

}  // namespace editor
