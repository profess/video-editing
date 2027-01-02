// More pictures for slow motion, made by macOS from the movement between two (plan 29 §4.7).
#pragma once

#include <functional>
#include <memory>

#include "processing/picture_steps.hpp"

namespace editor {

/// From macOS 15.4, if the Mac is good enough.
bool can_smooth_motion();

class Smoother {
 public:
  using Sink = std::function<void(const MadePicture&)>;

  /// `times` as many pictures, 2 or 4. `sink` gets them in order, the originals
  /// unchanged. Throws MediaError.
  Smoother(int times, Sink sink);
  ~Smoother();
  Smoother(const Smoother&) = delete;
  Smoother& operator=(const Smoother&) = delete;

  void add(MadePicture picture);

 private:
  struct State;
  std::unique_ptr<State> state_;
};

}  // namespace editor
