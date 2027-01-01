#include "engine/drawing/text_painter.hpp"

#include <QFont>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QTextLayout>
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <utility>
#include <vector>

#include "document/generic.hpp"
#include "document/text.hpp"
#include "document/text_style.hpp"
#include "playback/text_layout.hpp"

namespace editor {
namespace {

QString family_of(const std::string& name) {
  static const std::map<std::string, QString> families = {
      {"helvetica_neue", QStringLiteral("Helvetica Neue")},
      {"avenir_next", QStringLiteral("Avenir Next")},
      {"futura", QStringLiteral("Futura")},
      {"georgia", QStringLiteral("Georgia")},
      {"didot", QStringLiteral("Didot")},
      {"american_typewriter", QStringLiteral("American Typewriter")},
      {"menlo", QStringLiteral("Menlo")},
      {"impact", QStringLiteral("Impact")},
      {"arial_rounded", QStringLiteral("Arial Rounded MT Bold")},
      {"marker_felt", QStringLiteral("Marker Felt")},
      {"chalkboard", QStringLiteral("Chalkboard SE")}};
  static const QString bundled = [] {
    const int id =
        QFontDatabase::addApplicationFont(QStringLiteral(":/engine/fonts/DejaVuSans.ttf"));
    return QFontDatabase::applicationFontFamilies(id).value(0, QStringLiteral("DejaVu Sans"));
  }();
  const auto family = families.find(name);
  if (family == families.end() || !QFontDatabase::hasFamily(family->second)) return bundled;
  return family->second;
}

QFont font_of(const TextStyle& style) {
  const int size = std::max(static_cast<int>(raw(style.font_size)), 1);
  QFont font(family_of(font_name(style)));
  font.setPixelSize(size);
  font.setBold(is_bold(style));
  font.setItalic(is_italic(style));
  if (const int spacing = letter_spacing_percent(style); spacing != 0) {
    font.setLetterSpacing(QFont::AbsoluteSpacing, size * spacing / 100.0);
  }
  // Letters keep their shape and distance at every size.
  font.setHintingPreference(QFont::PreferNoHinting);
  return font;
}

QColor color_of(const std::string& name) { return QColor(QString::fromStdString(name)); }

/// `area` with its distances from `middle` multiplied.
QRectF spread(const QRectF& area, const QPointF& middle, double factor) {
  return {middle + (area.topLeft() - middle) * factor, area.size() * factor};
}

/// The part of the text, at scale 1, that any scale from `least` to `most` can show.
QRectF visible_area(const QRectF& canvas, const QPointF& middle, double least, double most) {
  const QRectF widest = spread(canvas, middle, 1 / least);
  // Around a middle outside the canvas, the areas of the other scales don't lie inside each other.
  return canvas.contains(middle) ? widest : widest | spread(canvas, middle, 1 / most);
}

/// Everything of the canvas that a text can cover while it moves, before it is turned.
QRectF needed_canvas(const TextLayer& layer, const QPointF& middle, int width, int height) {
  const TextArea needed = area_needed(layer);
  QRectF canvas(0, 0, width, height);
  if (needed.rises) canvas.setTop(-kRise * height);
  if (needed.turned) {  // the square around the middle that covers the canvas at any angle
    double reach = 0;
    for (const QPointF corner :
         {canvas.topLeft(), canvas.topRight(), canvas.bottomLeft(), canvas.bottomRight()}) {
      reach = std::max(reach, std::hypot(corner.x() - middle.x(), corner.y() - middle.y()));
    }
    canvas = QRectF(middle.x() - reach, middle.y() - reach, 2 * reach, 2 * reach);
  }
  if (!layer.scale && !needed.pops) return canvas;
  const double zoom = text_zoom(layer);
  const double least = (layer.scale ? zoom / 2 : zoom) * (needed.pops ? 0.5 : 1);
  return visible_area(canvas, middle, least, zoom);
}

bool is_white(QChar c) { return is_space(c.unicode()); }

/// The text as it is shown: capitals and line breaks.
QStringList shown_lines(const TextLayer& layer, const QFontMetricsF& metrics, int canvas_width) {
  QString text = QString::fromStdString(layer.text);
  if (is_uppercase(layer.style)) text = text.toUpper();
  const std::optional<int> width = width_percent(layer.style);
  if (!width) return text.split(u'\n');
  QStringList lines;
  for (const std::string& line :
       break_lines(text.toStdString(), *width * canvas_width / 100.0, [&](const std::string& part) {
         return metrics.horizontalAdvance(QString::fromStdString(part));
       })) {
    lines << QString::fromStdString(line);
  }
  return lines;
}

/// One line as it is painted: the part of it that is there already.
struct ShownLine {
  QString text;
  QPointF at;  // left end of the baseline
};

/// Goes through the lines letter by letter. `each(line, index, word)` gets the UTF-16 index of each
/// letter that isn't white space, and the number of its word; it returns false to stop.
void for_letters(const QStringList& lines, const auto& each) {
  int word = -1;
  for (qsizetype i = 0; i < lines.size(); ++i) {
    bool inside = false;
    for (qsizetype k = 0; k < lines[i].size(); ++k) {
      if (lines[i][k].isLowSurrogate()) continue;
      const bool letter = !is_white(lines[i][k]);
      if (letter && !inside) ++word;
      inside = letter;
      if (letter && !each(i, k, word)) return;
    }
  }
}

int count_letters(const QStringList& lines) {
  int count = 0;
  for_letters(lines, [&](qsizetype, qsizetype, int) { return ++count > 0; });
  return count;
}

/// The lines without what isn't shown yet.
QStringList begun_lines(const TextLayer& layer, const QStringList& lines) {
  const TextMotion& motion = layer.motion;
  if (!motion.letters && !motion.words) return lines;
  int most = std::numeric_limits<int>::max();
  if (motion.letters) {  // capitals can be more letters than were written: ß is SS
    const int written = count_letters(QString::fromStdString(layer.text).split(u'\n'));
    most = static_cast<int>(
        std::ceil(static_cast<double>(count_letters(lines)) * *motion.letters / written));
  }
  QStringList begun(lines.size());
  int count = 0;
  for_letters(lines, [&](qsizetype line, qsizetype at, int word) {
    if (++count > most || (motion.words && word >= *motion.words)) return false;
    begun[line] = lines[line].left(at + (lines[line][at].isHighSurrogate() ? 2 : 1));
    return true;
  });
  return begun;
}

/// From where to where a part of a line goes, from the line's left end.
std::pair<double, double> span_of(const QString& line, const QFont& font, qsizetype first,
                                  qsizetype end) {
  QTextLayout layout(line, font);
  layout.setCacheEnabled(true);
  layout.beginLayout();
  QTextLine all = layout.createLine();
  all.setNumColumns(static_cast<int>(line.size()));
  layout.endLayout();
  const double left = all.cursorToX(0);
  const double right = all.cursorToX(static_cast<int>(line.size()));
  const double start = std::min(left, right);  // the first letter is at the right in Arabic
  const double a = all.cursorToX(static_cast<int>(first)) - start;
  const double b = all.cursorToX(static_cast<int>(end)) - start;
  return {std::min(a, b), std::max(a, b)};
}

/// Where the word being said is, with some room around it.
std::optional<QRectF> word_place(const TextLayer& layer, const QStringList& lines,
                                 const QStringList& begun, const TextBox& box, const QFont& font,
                                 const QFontMetricsF& metrics) {
  if (!layer.word) return std::nullopt;
  qsizetype line = -1;
  qsizetype first = 0;
  qsizetype last = 0;
  for_letters(lines, [&](qsizetype i, qsizetype k, int word) {
    if (word != *layer.word) return word < *layer.word;
    if (line < 0) first = k;
    line = i;
    last = k + (lines[i][k].isHighSurrogate() ? 2 : 1);
    return true;
  });
  if (line < 0 || begun[line].size() <= first) return std::nullopt;
  const auto [left, right] = span_of(lines[line], font, first, last);
  const TextBox::Line& at = box.lines[static_cast<std::size_t>(line)];
  const double size = font.pixelSize();
  const double room = 0.1 * size;
  const double top = at.baseline - metrics.capHeight() - 0.2 * size;
  return QRectF(at.x + left - room, top, right - left + 2 * room, at.baseline + 0.28 * size - top);
}

/// Averages each pixel with its neighbours, up to `radius` away, along rows or columns.
void blur_once(QImage& image, int radius, bool rows) {
  const int length = rows ? image.width() : image.height();
  const int lines = rows ? image.height() : image.width();
  const qsizetype step = rows ? 1 : image.bytesPerLine();
  const qsizetype next = rows ? image.bytesPerLine() : 1;
  std::vector<uchar> line(static_cast<std::size_t>(length));
  for (int i = 0; i < lines; ++i) {
    uchar* pixel = image.bits() + i * next;
    for (int k = 0; k < length; ++k) line[static_cast<std::size_t>(k)] = pixel[k * step];
    int sum = 0;
    for (int k = 0; k < std::min(radius, length); ++k) sum += line[static_cast<std::size_t>(k)];
    for (int k = 0; k < length; ++k) {
      if (k + radius < length)
        sum += line[static_cast<std::size_t>(k) + static_cast<std::size_t>(radius)];
      if (k > radius) sum -= line[static_cast<std::size_t>(k - radius - 1)];
      pixel[k * step] = static_cast<uchar>(sum / (2 * radius + 1));
    }
  }
}

/// Paints the lines, with their outline below the letters. With `color`, all in that colour.
void paint_letters(QPainter& painter, const std::vector<ShownLine>& lines, const TextStyle& style,
                   const std::optional<QColor>& color = {}) {
  const double outline = outline_percent(style) * painter.font().pixelSize() / 100.0;
  if (outline > 0) {
    QPainterPath path;
    for (const ShownLine& line : lines) path.addText(line.at, painter.font(), line.text);
    const QColor drawn = color.value_or(color_of(outline_color(style)));
    painter.strokePath(path, QPen(drawn, 2 * outline, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
  }
  painter.setPen(color.value_or(color_of(raw(style.color))));
  for (const ShownLine& line : lines) painter.drawText(line.at, line.text);
}

}  // namespace

TextArea area_needed(const TextLayer& layer) {
  const std::string enter = enter_of(layer.style);
  const std::string leave = leave_of(layer.style);
  return {.turned = rotation_degrees(layer.style) != 0,
          .pops = enter == "pop" || leave == "pop",
          .rises = enter == "rise" || leave == "rise"};
}

double text_zoom(const TextLayer& layer) {
  return layer.scale ? std::exp2(std::ceil(std::log2(*layer.scale))) : 1;
}

TextImage paint_text(const TextLayer& layer, int canvas_width, int canvas_height, double scale) {
  const TextStyle& style = layer.style;
  const QFont font = font_of(style);
  const QFontMetricsF metrics(font);
  const QStringList texts = shown_lines(layer, metrics, canvas_width);
  std::vector<LineMetrics> lines;
  for (const QString& line : texts) {
    const QRectF bounds = metrics.tightBoundingRect(line);
    lines.push_back({.text = line.toStdString(),
                     .width = metrics.horizontalAdvance(line),
                     .ascent = -bounds.top(),
                     .descent = bounds.bottom()});
  }
  const TextBox box =
      text_layout(lines, std::round(metrics.ascent()) + std::round(metrics.descent()), style,
                  canvas_width, canvas_height);
  const QRectF behind =
      box.box ? QRectF(box.box->x, box.box->y, box.box->width, box.box->height) : QRectF();
  QRectF letters;
  for (std::size_t i = 0; i < box.lines.size(); ++i) {
    letters |= metrics.tightBoundingRect(texts[static_cast<qsizetype>(i)])
                   .translated(box.lines[i].x, box.lines[i].baseline);
  }
  const QPointF middle = (box.box ? behind : behind | letters).center();

  const QStringList begun = begun_lines(layer, texts);
  const std::optional<QRectF> word = word_place(layer, texts, begun, box, font, metrics);
  const std::optional<std::string> word_box = highlight_box_color(style);
  const double outline = outline_percent(style) * font.pixelSize() / 100.0;
  const double shadow = shadow_percent(style) * font.pixelSize() / 100.0;
  QRectF ink = letters.adjusted(-outline, -outline, outline + 2 * shadow, outline + 2 * shadow);
  ink |= behind;
  if (word && word_box) ink |= *word;
  ink &= needed_canvas(layer, middle, canvas_width, canvas_height);
  if (ink.isEmpty()) return {};

  scale *= text_zoom(layer);
  // Whole pixels, with one to spare for soft edges.
  const QRect pixels =
      QRectF(ink.topLeft() * scale, ink.size() * scale).toAlignedRect().adjusted(-1, -1, 1, 1);
  TextImage result{
      .image = QImage(pixels.size(), QImage::Format_RGBA8888_Premultiplied),
      .place = QRectF(QPointF(pixels.topLeft()) / scale, QSizeF(pixels.size()) / scale),
      .middle = middle};
  result.image.fill(Qt::transparent);
  const auto prepare = [&](QPainter& painter) {
    painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    painter.translate(-pixels.topLeft());
    painter.scale(scale, scale);
    painter.setFont(font);
  };
  std::vector<ShownLine> shown;
  for (std::size_t i = 0; i < box.lines.size(); ++i) {
    const auto index = static_cast<qsizetype>(i);
    double x = box.lines[i].x;
    // Arabic and Hebrew begin at the right.
    if (begun[index].size() < texts[index].size() && texts[index].isRightToLeft()) {
      x += lines[i].width - metrics.horizontalAdvance(begun[index]);
    }
    if (!begun[index].isEmpty()) shown.push_back({begun[index], QPointF(x, box.lines[i].baseline)});
  }

  QPainter painter(&result.image);
  prepare(painter);
  const auto fill = [&](const QRectF& area, const QColor& color, double corner) {
    if (corner == 0) {
      painter.fillRect(area, color);
      return;
    }
    QPainterPath path;
    path.addRoundedRect(area, corner, corner);
    painter.fillPath(path, color);
  };
  if (box.box) {
    QColor color = color_of(box_color(style));
    color.setAlpha((box_opacity_percent(style) * 255 + 50) / 100);
    fill(behind, color, behind.height() * box_corner_percent(style) / 100);
  }
  if (shadow > 0) {
    QImage alpha(pixels.size(), QImage::Format_Alpha8);
    alpha.fill(0);
    {
      QPainter below(&alpha);
      prepare(below);
      below.translate(shadow, shadow);
      paint_letters(below, shown, style, QColor(Qt::black));
    }
    // Three times a third of the shadow's size: as soft as it is far away.
    if (const int radius = static_cast<int>(std::lround(shadow * scale / 3)); radius > 0) {
      for (int i = 0; i < 3; ++i) {
        blur_once(alpha, radius, true);
        blur_once(alpha, radius, false);
      }
    }
    painter.save();
    painter.resetTransform();
    painter.setOpacity(0.6);
    painter.drawImage(0, 0, alpha);
    painter.restore();
  }
  if (word && word_box) fill(*word, color_of(*word_box), 0.15 * font.pixelSize());
  paint_letters(painter, shown, style);
  if (const auto color = highlight_color(style); word && color) {
    painter.setClipRect(
        QRectF(word->left(), pixels.top() / scale - 1, word->width(), pixels.height() / scale + 2)
            .intersected(word->adjusted(0, -font.pixelSize(), 0, font.pixelSize())));
    painter.setPen(color_of(*color));
    for (const ShownLine& line : shown) {
      if (line.at.y() > word->top() && line.at.y() < word->bottom()) {
        painter.drawText(line.at, line.text);
      }
    }
  }
  return result;
}

}  // namespace editor
