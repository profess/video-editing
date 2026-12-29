#include "engine/drawing/text_painter.hpp"

#include <QFont>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QPainter>
#include <algorithm>
#include <cmath>
#include <vector>

#include "document/generic.hpp"
#include "playback/text_layout.hpp"

namespace editor {
namespace {

QFont font_of(int size) {
  static const QString family = [] {
    const int id =
        QFontDatabase::addApplicationFont(QStringLiteral(":/engine/fonts/DejaVuSans.ttf"));
    return QFontDatabase::applicationFontFamilies(id).value(0, QStringLiteral("DejaVu Sans"));
  }();
  QFont font(family);
  font.setPixelSize(std::max(size, 1));
  // Letters keep their shape and distance at every size.
  font.setHintingPreference(QFont::PreferNoHinting);
  return font;
}

/// `area` with its distances from `middle` multiplied.
QRectF spread(const QRectF& area, const QPointF& middle, double factor) {
  return {middle + (area.topLeft() - middle) * factor, area.size() * factor};
}

/// The part of the text, at scale 1, that any scale from half the zoom to the zoom can show.
QRectF visible_area(const QRectF& canvas, const QPointF& middle, double zoom) {
  const QRectF widest = spread(canvas, middle, 2 / zoom);
  // Around a middle outside the canvas, the areas of the other scales don't lie inside each other.
  return canvas.contains(middle) ? widest : widest | spread(canvas, middle, 1 / zoom);
}

}  // namespace

double text_zoom(const TextLayer& layer) {
  return layer.scale ? std::exp2(std::ceil(std::log2(*layer.scale))) : 1;
}

TextImage paint_text(const TextLayer& layer, int canvas_width, int canvas_height, double scale) {
  const QFont font = font_of(static_cast<int>(raw(layer.style.font_size)));
  const QFontMetricsF metrics(font);
  std::vector<LineMetrics> lines;
  QRectF ink;  // of all lines, around the block's own place
  for (const QString& line : QString::fromStdString(layer.text).split(u'\n')) {
    const QRectF bounds = metrics.tightBoundingRect(line);
    lines.push_back({.text = line.toStdString(),
                     .width = metrics.horizontalAdvance(line),
                     .ascent = -bounds.top(),
                     .descent = bounds.bottom()});
  }
  const TextBox box =
      text_layout(lines, std::round(metrics.ascent()) + std::round(metrics.descent()), layer.style,
                  canvas_width, canvas_height);
  if (box.box) ink = QRectF(box.box->x, box.box->y, box.box->width, box.box->height);
  for (std::size_t i = 0; i < box.lines.size(); ++i) {
    ink |= metrics.tightBoundingRect(QString::fromStdString(box.lines[i].text))
               .translated(box.lines[i].x, box.lines[i].baseline);
  }
  const QPointF middle =
      (box.box ? QRectF(box.box->x, box.box->y, box.box->width, box.box->height) : ink).center();
  const QRectF canvas(0, 0, canvas_width, canvas_height);
  const double zoom = text_zoom(layer);
  ink &= layer.scale ? visible_area(canvas, middle, zoom) : canvas;
  if (ink.isEmpty()) return {};

  scale *= zoom;
  // Whole pixels, with one to spare for soft edges.
  const QRect pixels =
      QRectF(ink.topLeft() * scale, ink.size() * scale).toAlignedRect().adjusted(-1, -1, 1, 1);
  TextImage result{
      .image = QImage(pixels.size(), QImage::Format_RGBA8888_Premultiplied),
      .place = QRectF(QPointF(pixels.topLeft()) / scale, QSizeF(pixels.size()) / scale),
      .middle = middle};
  result.image.fill(Qt::transparent);
  QPainter painter(&result.image);
  painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
  painter.translate(-pixels.topLeft());
  painter.scale(scale, scale);
  if (box.box) {
    painter.fillRect(QRectF(box.box->x, box.box->y, box.box->width, box.box->height),
                     QColor(0, 0, 0, 128));
  }
  painter.setFont(font);
  painter.setPen(QColor(QString::fromStdString(raw(layer.style.color))));
  for (const TextBox::Line& line : box.lines) {
    painter.drawText(QPointF(line.x, line.baseline), QString::fromStdString(line.text));
  }
  return result;
}

}  // namespace editor
