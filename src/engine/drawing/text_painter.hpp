// Texts as images, with the bundled font of the web app (plan 13 §2.4).
#pragma once

#include <QImage>
#include <QRectF>

#include "playback/scene.hpp"

namespace editor {

struct TextImage {
  /// Colours multiplied by their opacity.
  QImage image;
  /// Where it goes, in project pixels. May reach beyond the canvas.
  QRectF place;
};

/// Draws a text for a canvas in project pixels, at `scale` image pixels per project pixel. Works on
/// any thread, but needs a QGuiApplication. The image is null if there is nothing to see.
TextImage paint_text(const TextLayer& layer, int canvas_width, int canvas_height, double scale);

}  // namespace editor
