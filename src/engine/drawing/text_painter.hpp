// Texts as images, with the bundled font of the web app (plan 13 §2.4).
#pragma once

#include <QImage>
#include <QRectF>

#include "playback/scene.hpp"

namespace editor {

struct TextImage {
  /// Colours multiplied by their opacity.
  QImage image;
  /// Where it goes at scale 1, in project pixels. May reach beyond the canvas.
  QRectF place;
  /// What an animated scale leaves in place, in project pixels.
  QPointF middle;
};

/// How much larger than at scale 1 an animated text is painted: a power of two, so that its letters
/// stay sharp and one image serves many scales. 1 if the scale isn't animated.
double text_zoom(const TextLayer& layer);

/// How much of a text must be painted beyond the canvas because it is turned or moves in or out.
/// An image serves another layer only if this is the same.
struct TextArea {
  bool turned = false;
  bool pops = false;
  bool rises = false;
  bool operator==(const TextArea&) const = default;
};
TextArea area_needed(const TextLayer& layer);

/// Draws a text for a canvas in project pixels, at `scale` image pixels per project pixel. Works on
/// any thread, but needs a QGuiApplication. The image is null if there is nothing to see.
TextImage paint_text(const TextLayer& layer, int canvas_width, int canvas_height, double scale);

}  // namespace editor
