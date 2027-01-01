// Draws frames without a window, into memory: for export and tests.
#pragma once

#include <QByteArray>
#include <memory>

#include "engine/preview.hpp"

namespace editor {

/// Must be used on the thread that made it. Throws std::runtime_error without a GPU.
class Offscreen {
 public:
  Offscreen(int width, int height);
  ~Offscreen();
  Offscreen(const Offscreen&) = delete;
  Offscreen& operator=(const Offscreen&) = delete;

  /// The frame's pixels, 4 bytes each (red, green, blue, unused), rows from top to bottom.
  QByteArray draw(const PreviewFrame& frame);
  /// How many images of texts were made so far.
  int texts_painted() const;

 private:
  struct State;
  std::unique_ptr<State> state_;
};

}  // namespace editor
