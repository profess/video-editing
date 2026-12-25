// Drawing frames with the GPU, without a window.
#include <gtest/gtest.h>

#include <QGuiApplication>
#include <chrono>
#include <cmath>
#include <thread>

#include "engine/drawing/offscreen.hpp"
#include "engine/drawing/text_painter.hpp"
#include "engine/preview.hpp"
#include "engine/video/video_decoder.hpp"
#include "media/frames.hpp"
#include "support.hpp"

namespace {

using editor::LayerPicture;
using editor::Offscreen;
using editor::PreviewFrame;
using editor::TextLayer;

const std::filesystem::path kMedia = std::filesystem::path(FIXTURES_DIR) / "media";

/// Qt's fonts need an application object.
class Application : public testing::Environment {
  void SetUp() override {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    static int count = 1;
    static char name[] = "drawing_tests";
    static char* arguments[] = {name};
    new QGuiApplication(count, arguments);  // never deleted: Qt can't be taken down after main()
  }
};
const auto* const kApplication = testing::AddGlobalTestEnvironment(new Application);

struct Colour {
  int r, g, b;
};

class Pixels {
 public:
  Pixels(QByteArray bytes, int width) : bytes_(std::move(bytes)), width_(width) {}
  Colour at(int x, int y) const {
    const auto* p = reinterpret_cast<const unsigned char*>(bytes_.constData()) +
                    4 * (static_cast<std::ptrdiff_t>(y) * width_ + x);
    return {p[0], p[1], p[2]};
  }
  bool is_black(int x, int y) const {
    const Colour c = at(x, y);
    return c.r + c.g + c.b == 0;
  }
  /// The smallest area with all pixels brighter than half.
  editor::Rect bright(int height) const {
    int left = width_, top = height, right = -1, bottom = -1;
    for (int y = 0; y < height; ++y) {
      for (int x = 0; x < width_; ++x) {
        if (at(x, y).g < 128) continue;
        left = std::min(left, x);
        right = std::max(right, x);
        top = std::min(top, y);
        bottom = std::max(bottom, y);
      }
    }
    return {left, top, right - left + 1, bottom - top + 1};
  }

 private:
  QByteArray bytes_;
  int width_;
};

editor::Picture first_picture(const std::filesystem::path& file) {
  editor::VideoDecoder decoder(file);
  auto picture = decoder.next();
  EXPECT_TRUE(picture);
  return *picture;
}

TextLayer text(const std::string& content, const std::string& position, bool background = false) {
  TextLayer layer{.item_id = "x", .text = content, .style = {}};
  layer.style.position = editor::TextPosition(position);
  layer.style.background = editor::Background(background);
  return layer;
}

TEST(Drawing, PutsPicturesInTheirPlace) {
  const editor::Picture picture = first_picture(kMedia / "footage.mkv");
  Offscreen target(640, 360);
  const Pixels pixels(
      target.draw(
          {.width = 320, .height = 180, .layers = {LayerPicture{{80, 90, 160, 90}, 0, picture}}}),
      640);
  // Drawn at twice the project's size: from (160, 180) to (480, 360).
  EXPECT_TRUE(pixels.is_black(155, 200));
  EXPECT_TRUE(pixels.is_black(300, 175));
  EXPECT_TRUE(pixels.is_black(485, 300));
  EXPECT_FALSE(pixels.is_black(170, 190));
  EXPECT_FALSE(pixels.is_black(470, 350));
}

TEST(Drawing, GivesTheColoursAndTurnFfmpegGives) {
  for (const char* name : {"footage.mkv", "rotated.mp4"}) {
    const QImage expected =
        QImage::fromData(QByteArray::fromStdString(editor::grab_frame(kMedia / name, 0)))
            .convertToFormat(QImage::Format_RGB888);
    ASSERT_FALSE(expected.isNull());
    editor::VideoDecoder decoder(kMedia / name);
    Offscreen target(expected.width(), expected.height());
    const editor::Rect all{0, 0, expected.width(), expected.height()};
    const Pixels pixels(
        target.draw({.width = expected.width(),
                     .height = expected.height(),
                     .layers = {LayerPicture{all, decoder.rotation(), *decoder.next()}}}),
        expected.width());
    double difference = 0;
    for (int y = 0; y < expected.height(); ++y) {
      for (int x = 0; x < expected.width(); ++x) {
        const uchar* p = expected.constScanLine(y) + 3 * static_cast<std::ptrdiff_t>(x);
        const Colour c = pixels.at(x, y);
        difference += std::abs(c.r - p[0]) + std::abs(c.g - p[1]) + std::abs(c.b - p[2]);
      }
    }
    EXPECT_LT(difference / (3.0 * expected.width() * expected.height()), 6) << name;
  }
}

TEST(Drawing, PutsTextOverPicturesWhereTheWebAppDoes) {
  Offscreen target(1920, 1080);
  const auto drawn = [&](const TextLayer& layer) {
    return Pixels(target.draw({.width = 1920, .height = 1080, .layers = {layer}}), 1920)
        .bright(1080);
  };
  // An H has straight edges. DejaVu Sans: 1493 of 2048 units high.
  const double height = 64 * 1493 / 2048.0;
  const editor::Rect top = drawn(text("H", "top"));
  EXPECT_NEAR(top.y, 86, 2);
  EXPECT_NEAR(top.height, height, 2);
  EXPECT_NEAR(top.x + top.width / 2.0, 960, 3);
  const editor::Rect center = drawn(text("H", "center"));
  EXPECT_NEAR(center.y + center.height / 2.0, 540, 2);
  const editor::Rect bottom = drawn(text("H\nH", "bottom"));
  EXPECT_NEAR(bottom.y + bottom.height, 994, 2);
  EXPECT_NEAR(bottom.height, 75 + height, 2);  // the lines of 64 px are 59 + 16 apart
}

TEST(Drawing, DarkensBehindTextWithABackground) {
  const editor::Picture picture = first_picture(kMedia / "footage.mkv");
  Offscreen target(320, 180);
  const auto brightness = [&](bool background) {
    PreviewFrame frame{
        .width = 320,
        .height = 180,
        .layers = {LayerPicture{{0, 0, 320, 180}, 0, picture}, text("....", "center", background)}};
    const Colour c = Pixels(target.draw(frame), 320).at(160, 82);  // in the box, above the dots
    return c.r + c.g + c.b;
  };
  EXPECT_NEAR(brightness(true), brightness(false) / 2.0, 6);
}

TEST(Drawing, SkipsTextOutsideTheCanvasAndEmptyText) {
  EXPECT_TRUE(editor::paint_text(text("", "center"), 320, 180, 1).image.isNull());
  EXPECT_TRUE(editor::paint_text(text(" \n ", "center"), 320, 180, 1).image.isNull());
  Offscreen target(320, 180);
  EXPECT_TRUE(Pixels(target.draw({.width = 320, .height = 180, .layers = {text(" ", "top")}}), 320)
                  .is_black(160, 90));
}

}  // namespace
