// Draws the layers of a frame with the GPU: for the window and for export (plan 13 §2.4).
#pragma once

#include <memory>

#include "engine/preview.hpp"

class QRhi;
class QRhiCommandBuffer;
class QRhiRenderTarget;
class QRhiResourceUpdateBatch;

namespace editor {

/// Belongs to one QRhi and its thread. Pictures are drawn from the decoder's memory, without a
/// copy. Two calls per frame: `prepare` before the render pass, `draw` inside it.
class FrameDrawer {
 public:
  explicit FrameDrawer(QRhi* rhi);
  ~FrameDrawer();
  FrameDrawer(const FrameDrawer&) = delete;
  FrameDrawer& operator=(const FrameDrawer&) = delete;

  /// Takes the frame's pictures and texts to the GPU, and draws clips with effects into pictures of
  /// their own; so no pass may be open on `commands`. The canvas fills the whole target.
  void prepare(const PreviewFrame& frame, QRhiRenderTarget* target,
               QRhiResourceUpdateBatch* updates, QRhiCommandBuffer* commands);
  /// Draws what was prepared, on a black background that the pass has cleared.
  void draw(QRhiCommandBuffer* commands);
  /// How many images of texts were made so far, for tests: a text that only moves needs one.
  int texts_painted() const;

 private:
  struct State;
  std::unique_ptr<State> state_;
};

}  // namespace editor
