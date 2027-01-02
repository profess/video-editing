// Drawing frames with the GPU, without a window.
#include <gtest/gtest.h>
#include <unistd.h>

#include <QGuiApplication>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <map>
#include <memory>
#include <thread>

#include "document/effects.hpp"
#include "document/transition_kinds.hpp"
#include "engine/drawing/offscreen.hpp"
#include "engine/drawing/text_painter.hpp"
#include "engine/preview.hpp"
#include "engine/video/video_decoder.hpp"
#include "made_video.hpp"
#include "media/frames.hpp"
#include "playback/placement.hpp"
#include "support.hpp"

namespace {

using editor::LayerPicture;
using editor::Offscreen;
using editor::placed;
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
      target.draw({.width = 320,
                   .height = 180,
                   .layers = {LayerPicture{placed({80, 90, 160, 90}), 0, picture}}}),
      640);
  // Drawn at twice the project's size: from (160, 180) to (480, 360).
  EXPECT_TRUE(pixels.is_black(155, 200));
  EXPECT_TRUE(pixels.is_black(300, 175));
  EXPECT_TRUE(pixels.is_black(485, 300));
  EXPECT_FALSE(pixels.is_black(170, 190));
  EXPECT_FALSE(pixels.is_black(470, 350));
}

int sum(const Colour& c) { return c.r + c.g + c.b; }

/// The first picture of footage.mkv over the whole of a 320 x 180 canvas.
LayerPicture whole() {
  return {placed({0, 0, 320, 180}), 0, first_picture(kMedia / "footage.mkv")};
}

TEST(Drawing, MixesByOpacity) {
  Offscreen target(320, 180);
  const auto draw = [&](std::vector<LayerPicture> layers) {
    PreviewFrame frame{.width = 320, .height = 180};
    for (LayerPicture& layer : layers) frame.layers.emplace_back(std::move(layer));
    return Pixels(target.draw(frame), 320).at(200, 60);
  };
  LayerPicture half = whole();
  half.place.opacity = 0.5;
  const Colour full = draw({whole()});
  const Colour over_black = draw({half});
  EXPECT_NEAR(over_black.r, full.r / 2.0, 2);
  EXPECT_NEAR(over_black.g, full.g / 2.0, 2);
  EXPECT_NEAR(over_black.b, full.b / 2.0, 2);
  EXPECT_NEAR(sum(draw({whole(), half})), sum(full), 5);  // over itself nothing changes
}

TEST(Drawing, TurnsPicturesAboutTheirMiddle) {
  Offscreen target(320, 180);
  LayerPicture layer = whole();
  layer.place = placed({110, 60, 100, 60});
  const Pixels upright(target.draw({.width = 320, .height = 180, .layers = {layer}}), 320);
  layer.place.rotation = 90;
  const Pixels turned(target.draw({.width = 320, .height = 180, .layers = {layer}}), 320);
  // 60 wide and 100 high about (160, 90).
  EXPECT_TRUE(turned.is_black(120, 90));
  EXPECT_TRUE(turned.is_black(200, 90));
  EXPECT_FALSE(turned.is_black(160, 45));
  EXPECT_FALSE(turned.is_black(160, 135));
  // Clockwise: 40 to the left of the middle goes 40 above it.
  EXPECT_NEAR(sum(turned.at(160, 50)), sum(upright.at(120, 90)), 40);
  EXPECT_NEAR(sum(turned.at(160, 130)), sum(upright.at(200, 90)), 40);
}

/// A picture of one colour, given as 8-bit BT.709 luma and chroma.
editor::Picture plain(int y, int cb, int cr) {
  const void* keys[] = {kCVPixelBufferIOSurfacePropertiesKey, kCVPixelBufferMetalCompatibilityKey};
  CFDictionaryRef empty =
      CFDictionaryCreate(nullptr, nullptr, nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                         &kCFTypeDictionaryValueCallBacks);
  const void* values[] = {empty, kCFBooleanTrue};
  CFDictionaryRef options = CFDictionaryCreate(
      nullptr, keys, values, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
  CVPixelBufferRef buffer = nullptr;
  CVPixelBufferCreate(nullptr, 64, 64, kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange, options,
                      &buffer);
  CFRelease(options);
  CFRelease(empty);
  CVPixelBufferLockBaseAddress(buffer, 0);
  for (std::size_t plane = 0; plane < 2; ++plane) {
    auto* bytes = static_cast<unsigned char*>(CVPixelBufferGetBaseAddressOfPlane(buffer, plane));
    const std::size_t count = CVPixelBufferGetBytesPerRowOfPlane(buffer, plane) *
                              CVPixelBufferGetHeightOfPlane(buffer, plane);
    for (std::size_t i = 0; i < count; ++i) {
      bytes[i] = static_cast<unsigned char>(plane == 0 ? y : i % 2 == 0 ? cb : cr);
    }
  }
  CVPixelBufferUnlockBaseAddress(buffer, 0);
  return {.us = 0, .pixels = {buffer, CFRelease}, .colour = {}};
}

TEST(Drawing, ChangesTheLook) {
  const editor::Picture grey = plain(126, 128, 128);  // 128, 128, 128
  const editor::Picture red = plain(88, 113, 195);    // 204, 51, 51
  struct Row {
    const char* name;
    editor::Look look;
    Colour grey, red;
  };
  const std::vector<Row> rows = {
      {"as it is", {}, {128, 128, 128}, {204, 51, 51}},
      {"brighter", {.brightness = 0.5}, {192, 192, 192}, {255, 77, 77}},
      {"darker", {.brightness = -0.5}, {64, 64, 64}, {102, 26, 26}},
      {"more contrast", {.contrast = 0.5}, {128, 128, 128}, {242, 13, 13}},
      {"no colour", {.saturation = -1}, {128, 128, 128}, {84, 84, 84}},
      {"warm", {.warmth = 1}, {154, 128, 102}, {245, 51, 41}},
      // First 255, 76.5, 76.5 without a limit in between: 306; then black and white.
      {"in order", {.brightness = 0.5, .saturation = -1}, {192, 192, 192}, {125, 125, 125}},
  };
  Offscreen target(64, 64);
  for (const Row& row : rows) {
    for (const auto& [picture, expected] : {std::pair(grey, row.grey), std::pair(red, row.red)}) {
      const LayerPicture layer{
          .place = placed({0, 0, 64, 64}), .picture = picture, .look = row.look};
      const Colour got =
          Pixels(target.draw({.width = 64, .height = 64, .layers = {layer}}), 64).at(32, 32);
      EXPECT_NEAR(got.r, expected.r, 3) << row.name;
      EXPECT_NEAR(got.g, expected.g, 3) << row.name;
      EXPECT_NEAR(got.b, expected.b, 3) << row.name;
    }
  }
}

// --- stills (plan 24) ---

/// A still of one colour, which is already multiplied by the opacity.
editor::Picture still(int width, int height, int b, int g, int r, int a) {
  const void* keys[] = {kCVPixelBufferIOSurfacePropertiesKey, kCVPixelBufferMetalCompatibilityKey};
  CFDictionaryRef empty =
      CFDictionaryCreate(nullptr, nullptr, nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                         &kCFTypeDictionaryValueCallBacks);
  const void* values[] = {empty, kCFBooleanTrue};
  CFDictionaryRef options = CFDictionaryCreate(
      nullptr, keys, values, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
  CVPixelBufferRef buffer = nullptr;
  CVPixelBufferCreate(nullptr, static_cast<std::size_t>(width), static_cast<std::size_t>(height),
                      kCVPixelFormatType_32BGRA, options, &buffer);
  CFRelease(options);
  CFRelease(empty);
  CVPixelBufferLockBaseAddress(buffer, 0);
  auto* bytes = static_cast<unsigned char*>(CVPixelBufferGetBaseAddress(buffer));
  const std::size_t count = CVPixelBufferGetBytesPerRow(buffer) * CVPixelBufferGetHeight(buffer);
  const int pixel[] = {b, g, r, a};
  for (std::size_t i = 0; i < count; ++i) bytes[i] = static_cast<unsigned char>(pixel[i % 4]);
  CVPixelBufferUnlockBaseAddress(buffer, 0);
  return {.us = 0, .pixels = {buffer, CFRelease}, .colour = {}};
}

TEST(Still, MixesByItsOwnOpacityAndTheClips) {
  Offscreen target(64, 64);
  const LayerPicture red{.place = placed({0, 0, 64, 64}), .picture = plain(88, 113, 195)};
  LayerPicture blue{.place = placed({0, 0, 32, 64}), .picture = still(8, 8, 128, 0, 0, 128)};
  const auto draw = [&] {
    return Pixels(target.draw({.width = 64, .height = 64, .layers = {red, blue}}), 64);
  };
  // 204, 51, 51 and blue, each by half.
  EXPECT_NEAR(draw().at(16, 32).r, 102, 2);
  EXPECT_NEAR(draw().at(16, 32).g, 25, 2);
  EXPECT_NEAR(draw().at(16, 32).b, 153, 2);
  EXPECT_NEAR(draw().at(48, 32).r, 204, 2);  // beside it
  blue.place.opacity = 0.5;
  EXPECT_NEAR(draw().at(16, 32).r, 153, 2);
  EXPECT_NEAR(draw().at(16, 32).b, 102, 2);
}

TEST(Still, ChangesItsLookLikeAVideo) {
  Offscreen target(64, 64);
  const auto draw = [&](const editor::Picture& picture, const editor::Look& look) {
    const LayerPicture layer{.place = placed({0, 0, 64, 64}), .picture = picture, .look = look};
    return Pixels(target.draw({.width = 64, .height = 64, .layers = {layer}}), 64).at(32, 32);
  };
  const editor::Picture red = still(8, 8, 51, 51, 204, 255);
  const auto expect = [](const Colour& got, const Colour& expected) {
    EXPECT_NEAR(got.r, expected.r, 2);
    EXPECT_NEAR(got.g, expected.g, 2);
    EXPECT_NEAR(got.b, expected.b, 2);
  };
  expect(draw(red, {}), {204, 51, 51});
  expect(draw(red, {.saturation = -1}), {84, 84, 84});
  expect(draw(red, {.brightness = 0.5}), {255, 77, 77});
  // The look is of the colour without the opacity: 245, 51, 41, then a half of it over black.
  expect(draw(still(8, 8, 26, 26, 102, 128), {.warmth = 1}), {123, 26, 20});
}

/// The first frame has everything: the picture is made smaller and blurred before it is drawn.
TEST(Still, GetsItsEffectsInTheFirstFrame) {
  Offscreen target(64, 64);
  editor::Effect blur{.type = editor::EffectType::make<"blur">()};
  const LayerPicture layer{.place = placed({16, 16, 32, 32}),
                           .picture = still(512, 512, 255, 255, 255, 255),
                           .effects = {editor::layer_effect(blur, 0)}};
  const auto draw = [&] { return target.draw({.width = 64, .height = 64, .layers = {layer}}); };
  const QByteArray first = draw();
  const Pixels pixels(first, 64);
  EXPECT_NEAR(pixels.at(32, 32).g, 255, 2);
  EXPECT_TRUE(pixels.is_black(4, 32));
  EXPECT_EQ(draw(), first);
}

/// The picture is found again by its pixels, and its two layers keep their own place and look.
TEST(Still, IsDrawnTwiceInOneFrame) {
  Offscreen target(64, 64);
  const editor::Picture red = still(8, 8, 0, 0, 255, 255);
  const LayerPicture left{.place = placed({0, 0, 32, 64}), .picture = red};
  const LayerPicture right{
      .place = placed({32, 0, 32, 64}), .picture = red, .look = {.saturation = -1}};
  const Pixels pixels(target.draw({.width = 64, .height = 64, .layers = {left, right}}), 64);
  EXPECT_NEAR(pixels.at(16, 32).r, 255, 1);
  EXPECT_NEAR(pixels.at(16, 32).g, 0, 1);
  EXPECT_NEAR(pixels.at(48, 32).r, pixels.at(48, 32).g, 1);
  EXPECT_NEAR(pixels.at(48, 32).g, 54, 2);  // 0.2126 of 255
}

/// Every pixel of the file counts: lines of one pixel become grey, not black or white.
TEST(Still, IsMadeSmallerSmoothly) {
  editor::Picture lines = still(512, 512, 0, 0, 0, 255);
  CVPixelBufferRef buffer = lines.pixels.get();
  CVPixelBufferLockBaseAddress(buffer, 0);
  auto* bytes = static_cast<unsigned char*>(CVPixelBufferGetBaseAddress(buffer));
  const std::size_t stride = CVPixelBufferGetBytesPerRow(buffer);
  for (std::size_t y = 0; y < 512; ++y) {
    for (std::size_t x = 0; x < 512; x += 2) {
      for (std::size_t c = 0; c < 3; ++c) bytes[y * stride + 4 * x + c] = 255;
    }
  }
  CVPixelBufferUnlockBaseAddress(buffer, 0);
  Offscreen target(64, 64);
  const LayerPicture layer{.place = placed({0, 0, 64, 64}), .picture = lines};
  const Pixels pixels(target.draw({.width = 64, .height = 64, .layers = {layer}}), 64);
  for (int x = 4; x < 60; x += 7) EXPECT_NEAR(pixels.at(x, 32).g, 128, 3);
}

// --- shapes (plan 24) ---

using Size = editor::DecimalBetween<0.1, 300>;

/// At one second of two, as the project has it, over the whole canvas.
editor::ShapeItem shape(const std::string& kind, double width = 100, double height = 100) {
  editor::ShapeItem item{.id = "s",
                         .shape = editor::ShapeKind::from_string(kind).value(),
                         .timeline_start_ms = 0,
                         .duration_ms = 2000,
                         .style = {}};
  item.style.width_percent = std::optional(Size(width));
  item.style.height_percent = std::optional(Size(height));
  return item;
}
editor::ShapeColor colour(const std::string& name) { return std::optional(editor::Color(name)); }
Pixels draw_shape(const editor::ShapeItem& item, std::int64_t frame = 30, int width = 64,
                  int height = 64, int scale = 1) {
  Offscreen target(width * scale, height * scale);
  PreviewFrame shown{.width = width, .height = height};
  shown.layers.emplace_back(editor::shape_layer(item, frame, 30, width, height));
  return {target.draw(shown), width * scale};
}
void expect_colour(const Colour& got, const Colour& expected) {
  EXPECT_NEAR(got.r, expected.r, 3);
  EXPECT_NEAR(got.g, expected.g, 3);
  EXPECT_NEAR(got.b, expected.b, 3);
}
constexpr Colour kWhite{255, 255, 255};
constexpr Colour kBlack{0, 0, 0};
constexpr Colour kRed{255, 0, 0};

TEST(Shapes, ARectangleFillsItsPixelsExactly) {
  editor::ShapeItem item = shape("rectangle", 50, 50);
  item.style.color = colour("#FF0000");
  const Pixels pixels = draw_shape(item);
  for (int at = 0; at < 64; ++at) {
    const Colour expected = at >= 16 && at < 48 ? kRed : kBlack;
    expect_colour(pixels.at(at, 32), expected);
    expect_colour(pixels.at(32, at), expected);
  }
  item.style.x_percent = std::optional(editor::DecimalBetween<-200, 200>(25.0));
  const Pixels moved = draw_shape(item);
  expect_colour(moved.at(31, 32), kBlack);
  expect_colour(moved.at(32, 32), kRed);
  expect_colour(moved.at(63, 32), kRed);
}

TEST(Shapes, HaveTheirForms) {
  const Pixels ellipse = draw_shape(shape("ellipse"));
  expect_colour(ellipse.at(32, 32), kWhite);
  expect_colour(ellipse.at(0, 32), kWhite);
  for (const auto& [x, y] : {std::pair(0, 0), {63, 0}, {0, 63}, {63, 63}}) {
    expect_colour(ellipse.at(x, y), kBlack);
  }
  const Pixels triangle = draw_shape(shape("triangle"));
  expect_colour(triangle.at(32, 60), kWhite);
  expect_colour(triangle.at(2, 2), kBlack);
  const Pixels arrow = draw_shape(shape("arrow"));
  expect_colour(arrow.at(10, 32), kWhite);
  expect_colour(arrow.at(10, 10), kBlack);
  expect_colour(arrow.at(62, 32), kWhite);
  const Pixels star = draw_shape(shape("star"));
  expect_colour(star.at(32, 32), kWhite);
  expect_colour(star.at(32, 4), kWhite);
  expect_colour(star.at(16, 4), kBlack);  // between two points
  editor::ShapeItem round = shape("rectangle");
  round.style.corner_percent = std::optional(editor::IntBetween<0, 50>(50));
  expect_colour(draw_shape(round).at(1, 1), kBlack);
  expect_colour(draw_shape(round).at(32, 0), kWhite);
}

/// The distance to its edge jumps there.
TEST(Shapes, AFlatEllipseHasNoLineInItsMiddle) {
  const Pixels pixels = draw_shape(shape("ellipse", 100, 5), 30, 640, 360);
  for (int x = 20; x < 620; x += 3) {
    expect_colour(pixels.at(x, 179), kWhite);
    expect_colour(pixels.at(x, 180), kWhite);
  }
}

TEST(Shapes, HaveGradients) {
  editor::ShapeItem item = shape("rectangle");
  item.style.color = colour("#000000");
  item.style.second_color = std::optional(editor::Color(std::string("#FFFFFF")));
  const Pixels across = draw_shape(item);
  item.style.gradient_degrees = std::optional(editor::IntBetween<0, 360>(90));
  const Pixels down = draw_shape(item);
  for (const auto& [at, grey] : {std::pair(0, 2), {31, 126}, {63, 253}}) {
    expect_colour(across.at(at, 20), {grey, grey, grey});
    expect_colour(down.at(20, at), {grey, grey, grey});
  }
}

TEST(Shapes, GrowWhileTheyAreShown) {
  editor::ShapeItem item = shape("rectangle");
  const auto reveal = [&](const char* direction) {
    item.style.reveal = std::optional(
        rfl::Literal<"none", "right", "left", "down", "up">::from_string(direction).value());
  };
  reveal("right");  // 60 frames; after the 30th it is half there
  const Pixels right = draw_shape(item, 29);
  expect_colour(right.at(31, 32), kWhite);
  expect_colour(right.at(32, 32), kBlack);
  expect_colour(draw_shape(item, 59).at(63, 32), kWhite);
  reveal("up");
  const Pixels up = draw_shape(item, 29);
  expect_colour(up.at(32, 32), kWhite);
  expect_colour(up.at(32, 31), kBlack);
  // In its own axes: to the right is down after a quarter turn.
  reveal("right");
  item.style.rotation_degrees = std::optional(editor::IntBetween<-360, 360>(90));
  const Pixels turned = draw_shape(item, 29);
  expect_colour(turned.at(32, 31), kWhite);
  expect_colour(turned.at(32, 32), kBlack);
}

TEST(Shapes, CanBeOnlyAnOutline) {
  editor::ShapeItem item = shape("rectangle");
  item.style.outline_percent = std::optional(editor::DecimalBetween<0, 20>(12.5));
  item.style.outline_color = std::optional(editor::Color(std::string("#FF0000")));
  const Pixels filled = draw_shape(item);
  expect_colour(filled.at(7, 32), kRed);
  expect_colour(filled.at(8, 32), kWhite);
  item.style.filled = std::optional(false);
  const Pixels open = draw_shape(item);
  expect_colour(open.at(4, 32), kRed);
  expect_colour(open.at(32, 32), kBlack);
}

TEST(Shapes, MixByOpacityAndLookTheSameAtAnySize) {
  editor::ShapeItem item = shape("rectangle", 50, 50);
  item.style.color = colour("#FF0000");
  item.style.opacity_percent = std::optional(editor::IntBetween<0, 100>(50));
  const Pixels large = draw_shape(item, 30, 64, 64, 3);
  expect_colour(large.at(96, 96), {128, 0, 0});
  expect_colour(large.at(48, 96), {128, 0, 0});
  expect_colour(large.at(47, 96), kBlack);
}

// --- effects (plan 21) ---

struct Settings {
  std::optional<int> amount = {}, size = {}, angle = {}, hue = {};
};
editor::Effect effect(const std::string& type, const Settings& settings = {}) {
  using Percent = editor::IntBetween<-100, 100>;
  using Size = editor::IntBetween<0, 100>;
  using Degrees = editor::IntBetween<0, 360>;
  editor::Effect result{.type = editor::EffectType::from_string(type).value()};
  if (settings.amount) result.amount_percent = std::optional(Percent(*settings.amount));
  if (settings.size) result.size_percent = std::optional(Size(*settings.size));
  if (settings.angle) result.angle_degrees = std::optional(Degrees(*settings.angle));
  if (settings.hue) result.hue_degrees = std::optional(Degrees(*settings.hue));
  return result;
}

Pixels draw_layers(int width, int height, std::vector<LayerPicture> layers) {
  static std::map<std::pair<int, int>, std::unique_ptr<Offscreen>> targets;
  auto& target = targets[{width, height}];
  if (!target) target = std::make_unique<Offscreen>(width, height);
  PreviewFrame frame{.width = width, .height = height};
  for (LayerPicture& layer : layers) frame.layers.emplace_back(std::move(layer));
  return Pixels(target->draw(frame), width);
}

std::vector<editor::LayerEffect> now(const std::vector<editor::Effect>& effects) {
  std::vector<editor::LayerEffect> result;
  for (const editor::Effect& one : effects) result.push_back(editor::layer_effect(one, 0));
  return result;
}

LayerPicture layer_of(const editor::Picture& picture, const editor::Rect& rect,
                      const std::vector<editor::Effect>& effects) {
  return {.place = placed(rect), .picture = picture, .effects = now(effects)};
}

void expect_near(const Colour& got, const Colour& expected, double off, const std::string& what) {
  EXPECT_NEAR(got.r, expected.r, off) << what;
  EXPECT_NEAR(got.g, expected.g, off) << what;
  EXPECT_NEAR(got.b, expected.b, off) << what;
}

double mean(const Pixels& pixels, int width, int height) {
  double total = 0;
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) total += sum(pixels.at(x, y)) / 3.0;
  }
  return total / (width * height);
}

TEST(Effects, ChangeColoursAsPlanned) {
  const editor::Picture grey = plain(126, 128, 128);
  const editor::Picture red = plain(88, 113, 195);
  struct Row {
    std::vector<editor::Effect> effects;
    std::optional<Colour> grey;
    Colour red;
  };
  const Colour same{128, 128, 128};
  // Worked out from the formulas in the plan.
  const std::vector<Row> rows = {
      {{effect("exposure", {.amount = 50})}, Colour{175, 175, 175}, {255, 70, 70}},
      {{effect("exposure", {.amount = -50})}, Colour{93, 93, 93}, {149, 37, 37}},
      {{effect("tint", {.amount = 100})}, Colour{141, 102, 141}, {224, 41, 56}},
      {{effect("highlights", {.amount = -100})}, Colour{123, 123, 123}, {204, 51, 51}},
      {{effect("shadows", {.amount = 100})}, Colour{133, 133, 133}, {215, 95, 95}},
      {{effect("vibrance", {.amount = 100})}, same, {252, 38, 38}},
      {{effect("vibrance", {.amount = -100})}, same, {156, 64, 64}},
      {{effect("fade", {.amount = 100})}, Colour{147, 147, 147}, {204, 89, 89}},
      {{effect("colorize", {.amount = 100, .hue = 35})}, Colour{128, 101, 64}, {84, 66, 42}},
      {{effect("split_tone", {.amount = 100, .hue = 30})}, same, {185, 54, 76}},
      {{effect("keep_color", {.amount = 100, .size = 20, .hue = 0})}, same, {204, 51, 51}},
      {{effect("keep_color", {.amount = 100, .size = 20, .hue = 120})}, same, {84, 84, 84}},
      {{effect("invert", {.amount = 100})}, Colour{127, 127, 127}, {51, 204, 204}},
      {{effect("posterize", {.amount = 80})}, std::nullopt, {219, 36, 36}},
      {{effect("invert"), effect("exposure", {.amount = -50})}, std::nullopt, {37, 149, 149}},
      {{effect("exposure", {.amount = -50}), effect("invert")}, std::nullopt, {106, 218, 218}},
  };
  for (const Row& row : rows) {
    const std::string name = row.effects.front().type.name();
    const editor::Rect all{0, 0, 64, 64};
    expect_near(draw_layers(64, 64, {layer_of(red, all, row.effects)}).at(32, 32), row.red, 3,
                name + " on red");
    if (!row.grey) continue;
    expect_near(draw_layers(64, 64, {layer_of(grey, all, row.effects)}).at(32, 32), *row.grey, 3,
                name + " on grey");
  }
}

/// What a plain picture is with an effect: its colour and how opaque it is, from drawing it over
/// black and over white.
std::pair<Colour, double> with_effect(const Colour& own, const editor::Effect& applied) {
  const auto over = [&](int grey) {
    return draw_layers(64, 64,
                       {layer_of(still(8, 8, grey, grey, grey, 255), {0, 0, 64, 64}, {}),
                        layer_of(still(8, 8, own.b, own.g, own.r, 255), {0, 0, 64, 64}, {applied})})
        .at(32, 32);
  };
  const Colour black = over(0);
  return {black, 1 - (over(255).g - black.g) / 255.0};
}

TEST(Effects, MakeABackgroundTransparent) {
  struct Row {
    Colour own;
    editor::Effect effect;
    double opacity;
    /// Only for opaque colours.
    std::optional<Colour> after = {};
  };
  const auto key = effect("chroma_key");
  const auto dark = effect("luma_key", {.amount = 20, .size = 10});
  const auto bright = effect("luma_key", {.amount = -20, .size = 10});
  const auto grey = [](double part) {
    const int value = static_cast<int>(std::lround(part * 255));
    return Colour{value, value, value};
  };
  // From the table in plan 28 §4.3.
  const std::vector<Row> rows = {
      {{0, 255, 0}, key, 0},
      {{60, 180, 75}, key, 0},
      {{40, 140, 60}, key, 0},
      {{110, 150, 115}, key, 1, Colour{134, 140, 139}},
      {{210, 160, 130}, key, 1, Colour{210, 160, 130}},
      {{128, 128, 128}, key, 1, Colour{128, 128, 128}},
      {{204, 51, 51}, key, 1, Colour{204, 51, 51}},
      {{40, 60, 160}, key, 1, Colour{40, 60, 160}},
      {{40, 70, 180}, effect("chroma_key", {.hue = 225}), 0},
      {{40, 70, 180}, effect("chroma_key", {.hue = 240}), 0.05},
      {grey(0.1), dark, 0},
      {grey(0.2), dark, 0.49},
      {grey(0.3), dark, 1, grey(0.3)},
      {grey(0.75), bright, 1, grey(0.75)},
      {grey(0.8), bright, 0.51},
      {grey(0.86), bright, 0},
  };
  for (const Row& row : rows) {
    const std::string name = row.effect.type.name() + " on " + std::to_string(row.own.r) + " " +
                             std::to_string(row.own.g) + " " + std::to_string(row.own.b);
    const auto [colour, opacity] = with_effect(row.own, row.effect);
    EXPECT_NEAR(opacity, row.opacity, 0.02) << name;
    if (row.after) expect_near(colour, *row.after, 3, name);
  }
}

TEST(Effects, OfTheShapeLeaveAPlainPictureAsItIs) {
  const editor::Picture red = plain(88, 113, 195);
  for (const char* name : {"blur", "motion_blur", "zoom_blur", "sharpen", "pixelate", "mirror",
                           "rgb_split", "glitch", "wave"}) {
    LayerPicture layer = layer_of(red, {0, 0, 64, 64}, {effect(name)});
    layer.source_ms = 700;
    const Pixels pixels = draw_layers(64, 64, {layer});
    for (const auto& [x, y] : {std::pair(32, 32), {0, 0}, {63, 63}, {0, 40}, {30, 63}}) {
      expect_near(pixels.at(x, y), {204, 51, 51}, 3, name);
    }
  }
}

/// No line where a small picture ends.
TEST(Effects, TreatTheBorderOfASmallPictureLikeItsMiddle) {
  for (const char* name : {"sharpen", "edges"}) {
    const Pixels pixels = draw_layers(
        64, 64,
        {layer_of(plain(126, 128, 128), {16, 16, 32, 32}, {effect(name, {.amount = 100})})});
    for (const auto& [x, y] : {std::pair(16, 30), {47, 30}, {30, 16}, {16, 16}, {47, 47}}) {
      expect_near(pixels.at(x, y), pixels.at(32, 32), 3, name);
    }
    EXPECT_TRUE(pixels.is_black(15, 30)) << name;
  }
}

TEST(Effects, BlurSpreadsAnEdgeEvenly) {
  // A radius of 0.1 of 200 is 20 pixels. The edge lies between 99 and 100.
  const Pixels pixels = draw_layers(
      200, 200,
      {layer_of(plain(235, 128, 128), {-100, 0, 200, 200}, {effect("blur", {.amount = 100})})});
  EXPECT_NEAR((pixels.at(99, 100).g + pixels.at(100, 100).g) / 2.0, 128, 4);
  for (int x = 75; x < 125; ++x) EXPECT_GE(pixels.at(x, 100).g + 1, pixels.at(x + 1, 100).g) << x;
  EXPECT_NEAR(pixels.at(78, 100).g, 255, 1);
  EXPECT_NEAR(pixels.at(121, 100).g, 0, 1);
}

TEST(Effects, OnlyBrightPicturesGlow) {
  const auto beside = [](int luma) {
    return draw_layers(200, 200,
                       {layer_of(plain(luma, 128, 128), {-100, 0, 200, 200},
                                 {effect("glow", {.amount = 100, .size = 50})})})
        .at(104, 100)
        .g;
  };
  EXPECT_GT(beside(235), 60);
  EXPECT_LE(beside(71), 1);  // 64 of 255
}

TEST(Effects, VignetteDarkensTheCorners) {
  const Pixels pixels = draw_layers(
      64, 64,
      {layer_of(plain(235, 128, 128), {0, 0, 64, 64}, {effect("vignette", {.amount = 80})})});
  EXPECT_NEAR(pixels.at(32, 32).g, 255, 2);
  EXPECT_LT(pixels.at(1, 1).g, pixels.at(1, 32).g - 20);
  EXPECT_LT(pixels.at(1, 1).g, pixels.at(32, 1).g - 20);
}

/// Colours and brightness that change everywhere, with sharp edges, bright and dark parts.
editor::Picture pattern() {
  editor::Picture picture = plain(16, 128, 128);
  CVPixelBufferRef buffer = picture.pixels.get();
  CVPixelBufferLockBaseAddress(buffer, 0);
  for (std::size_t plane = 0; plane < 2; ++plane) {
    auto* bytes = static_cast<unsigned char*>(CVPixelBufferGetBaseAddressOfPlane(buffer, plane));
    const std::size_t row = CVPixelBufferGetBytesPerRowOfPlane(buffer, plane);
    const std::size_t side = plane == 0 ? 64 : 32;
    for (std::size_t y = 0; y < side; ++y) {
      for (std::size_t x = 0; x < side; ++x) {
        unsigned char* p = bytes + y * row + x * (plane + 1);
        if (plane == 0) {
          p[0] = static_cast<unsigned char>(x > 20 && x < 30 && y > 8 && y < 24 ? 235
                                                                                : 30 + 2 * x + y);
        } else {
          p[0] = static_cast<unsigned char>(100 + x * 2);
          p[1] = static_cast<unsigned char>(100 + y * 2);
        }
      }
    }
  }
  CVPixelBufferUnlockBaseAddress(buffer, 0);
  return picture;
}

TEST(Effects, MirrorShowsOneHalfOnBothSides) {
  const auto drawn = [](int angle, double rotation) {
    LayerPicture layer =
        layer_of(pattern(), {0, 0, 320, 180}, {effect("mirror", {.angle = angle})});
    // Turned by 90 degrees, it still covers the canvas.
    if (rotation != 0) layer.place = placed({-160, -90, 640, 360});
    layer.place.rotation = rotation;
    return draw_layers(320, 180, {layer});
  };
  const Pixels sides = drawn(0, 0);
  const Pixels halves = drawn(90, 0);
  const Pixels turned = drawn(0, 90);
  const Pixels usual = draw_layers(320, 180, {layer_of(pattern(), {0, 0, 320, 180}, {})});
  for (const auto& [x, y] : {std::pair(20, 30), {100, 60}, {150, 140}, {70, 85}}) {
    expect_near(sides.at(x, y), sides.at(319 - x, y), 3, "sides");
    expect_near(sides.at(x, y), usual.at(x, y), 3, "the left half stays");
    expect_near(halves.at(x, y), halves.at(x, 179 - y), 3, "halves");
    expect_near(turned.at(x, y), turned.at(x, 179 - y), 3, "turned");
  }
}

TEST(Drawing, FlipsPicturesBeforeTurningAndEffects) {
  // White on its left half.
  editor::Picture half = plain(16, 128, 128);
  CVPixelBufferRef buffer = half.pixels.get();
  CVPixelBufferLockBaseAddress(buffer, 0);
  auto* luma = static_cast<unsigned char*>(CVPixelBufferGetBaseAddressOfPlane(buffer, 0));
  for (std::size_t y = 0; y < 64; ++y) {
    std::fill_n(luma + y * CVPixelBufferGetBytesPerRowOfPlane(buffer, 0), 32, 235);
  }
  CVPixelBufferUnlockBaseAddress(buffer, 0);
  const auto drawn = [&](bool x, bool y, double degrees, std::vector<editor::Effect> effects) {
    editor::Clip clip;
    clip.flip_x = x;
    clip.flip_y = y;
    clip.rotation_degrees = degrees;
    return draw_layers(64, 64,
                       {{.place = editor::placement_of(clip, 64, 64, 64, 64, 0),
                         .picture = half,
                         .effects = now(effects)}});
  };
  const auto is_white = [](const Pixels& pixels, int x, int y) { return pixels.at(x, y).g > 200; };
  struct Point {
    int x, y;
  };
  constexpr Point kLeft{8, 32}, kRight{56, 32}, kTop{32, 8}, kBottom{32, 56};
  struct Row {
    const char* name;
    Pixels pixels;
    Point white, black;
  };
  const std::vector<Row> rows = {
      {"as it is", drawn(false, false, 0, {}), kLeft, kRight},
      {"flip_x", drawn(true, false, 0, {}), kRight, kLeft},
      {"flip_y", drawn(false, true, 0, {}), kLeft, kRight},
      {"90 degrees", drawn(false, false, 90, {}), kTop, kBottom},
      {"flip_x, 90 degrees", drawn(true, false, 90, {}), kBottom, kTop},
      {"flip_y, 90 degrees", drawn(false, true, 90, {}), kTop, kBottom},
      {"flip_x, invert", drawn(true, false, 0, {effect("invert", {.amount = 100})}), kLeft, kRight},
  };
  for (const Row& row : rows) {
    EXPECT_TRUE(is_white(row.pixels, row.white.x, row.white.y)) << row.name;
    EXPECT_FALSE(is_white(row.pixels, row.black.x, row.black.y)) << row.name;
  }
}

TEST(Effects, GrainMovesWithTheSource) {
  const auto drawn = [](double source_ms) {
    LayerPicture layer = layer_of(plain(126, 128, 128), {0, 0, 640, 360},
                                  {effect("grain", {.amount = 100, .size = 100})});
    layer.source_ms = source_ms;
    return draw_layers(640, 360, {layer});
  };
  const Pixels first = drawn(500);
  const Pixels again = drawn(500);
  const Pixels later = drawn(1500);
  int differs = 0;
  for (int x = 0; x < 640; x += 5) {
    EXPECT_EQ(first.at(x, 100).g, again.at(x, 100).g);
    differs += std::abs(first.at(x, 100).g - later.at(x, 100).g) > 3;
  }
  EXPECT_GT(differs, 64);
  EXPECT_NEAR(mean(first, 640, 360), 128, 2);
}

TEST(Effects, GetTheOpacityOfTheClip) {
  LayerPicture layer = layer_of(plain(88, 113, 195), {0, 0, 64, 64}, {effect("invert")});
  layer.place.opacity = 0.5;
  expect_near(draw_layers(64, 64, {layer}).at(32, 32), {26, 102, 102}, 3, "half");
}

/// This finds a uniform buffer or a picture that two passes of a frame share.
TEST(Effects, OfTwoClipsDoNotMix) {
  const editor::Picture red = plain(88, 113, 195);
  for (int time = 0; time < 3; ++time) {  // later frames use pictures again
    const Pixels pixels = draw_layers(
        64, 64,
        {layer_of(red, {0, 0, 32, 64}, {effect("exposure", {.amount = -50}), effect("blur")}),
         layer_of(red, {32, 0, 32, 64}, {effect("invert")}), layer_of(red, {0, 48, 64, 16}, {})});
    expect_near(pixels.at(8, 20), {149, 37, 37}, 3, "first");
    expect_near(pixels.at(50, 20), {51, 204, 204}, 3, "second");
    expect_near(pixels.at(32, 58), {204, 51, 51}, 3, "without effects");
  }
}

TEST(Effects, LookTheSameAtAnySize) {
  const LayerPicture layer =
      layer_of(pattern(), {0, 0, 320, 180},
               {effect("blur", {.amount = 20}), effect("glow"), effect("vignette")});
  const auto drawn = [&](int width, int height) {
    Offscreen target(width, height);
    return Pixels(target.draw({.width = 320, .height = 180, .layers = {layer}}), width);
  };
  const Pixels small = drawn(640, 360);
  const Pixels large = drawn(1280, 720);
  double difference = 0;
  for (int y = 0; y < 360; ++y) {
    for (int x = 0; x < 640; ++x) {
      double four = 0;
      for (const auto& [i, j] : {std::pair(0, 0), {1, 0}, {0, 1}, {1, 1}}) {
        four += sum(large.at(2 * x + i, 2 * y + j)) / 4.0;
      }
      difference += std::abs(four - sum(small.at(x, y))) / 3;
    }
  }
  EXPECT_LT(difference / (640 * 360), 3);
}

// --- masks (plan 28 §4.1) ---

editor::MaskArea area(const std::string& kind, std::vector<editor::AreaPlace> places) {
  return {.shape = editor::MaskShape::from_string(kind).value(), .places = std::move(places)};
}
/// A rectangle between two parts of the picture's width, from top to bottom.
editor::MaskArea across(int from, int to) {
  return area("rectangle", {{.x = (from + to) / 2, .y = 500, .width = to - from, .height = 1000}});
}

/// How a picture of 64 x 64 is drawn with a mask on the whole clip, or on its one effect.
struct Masked {
  editor::Mask mask;
  std::vector<editor::Effect> effects = {};
  double source_ms = 0;
  editor::Clip clip = {};
  int width = 64;
};
Pixels draw_masked(const Masked& row) {
  const editor::Placement place = editor::placement_of(row.clip, row.width, 64, 64, 64, 0);
  LayerPicture layer{.place = place,
                     .picture = still(row.width, 64, 255, 255, 255, 255),
                     .effects = now(row.effects)};
  const auto at_now = editor::mask_now(row.mask, place, row.source_ms);
  if (row.effects.empty()) {
    layer.mask = at_now;
  } else {
    layer.effects.front().mask = at_now;
  }
  return draw_layers(64, 64, {layer});
}

struct Seen {
  int x, y, grey;
};
void expect_seen(const Pixels& pixels, const std::vector<Seen>& points, const std::string& name) {
  for (const Seen& point : points) {
    expect_near(pixels.at(point.x, point.y), {point.grey, point.grey, point.grey}, 3,
                name + " at " + std::to_string(point.x) + ", " + std::to_string(point.y));
  }
}

TEST(Masks, CutOutWhatTheyShould) {
  const auto middle = area("rectangle", {{}});
  const auto inverted = [](editor::MaskArea one) {
    editor::Mask mask{.areas = {std::move(one)}};
    mask.inverted = std::optional(true);
    return mask;
  };
  editor::Mask soft{.areas = {middle}};
  soft.feather_percent = std::optional(editor::IntBetween<0, 50>(25));
  editor::Clip aside, cover, flipped;
  aside.x_percent = 25;
  cover.fit = std::optional(editor::ClipFit::make<"cover">());
  flipped.flip_x = true;
  const auto moving = area(
      "rectangle", {{.at_ms = 0, .x = 250, .width = 250}, {.at_ms = 1000, .x = 750, .width = 250}});
  const auto leaving = area("rectangle", {{.at_ms = 0}, {.at_ms = 1000, .width = 0}});
  const auto invert = effect("invert", {.amount = 100});
  struct Row {
    const char* name;
    Masked masked;
    std::vector<Seen> seen;
  };
  const std::vector<Row> rows = {
      {"rectangle",
       {{.areas = {middle}}},
       {{16, 32, 255}, {47, 32, 255}, {15, 32, 0}, {48, 32, 0}, {32, 16, 255}, {32, 48, 0}}},
      {"inverted",
       {inverted(middle)},
       {{16, 32, 0}, {47, 32, 0}, {15, 32, 255}, {48, 32, 255}, {32, 16, 0}, {32, 48, 255}}},
      {"ellipse",
       {{.areas = {area("ellipse", {{.width = 1000, .height = 1000}})}}},
       {{32, 32, 255}, {1, 1, 0}, {62, 1, 0}, {1, 62, 0}, {62, 62, 0}, {32, 2, 255}}},
      {"soft edge", {soft}, {{16, 32, 135}, {7, 32, 0}, {24, 32, 255}}},
      {"effect on the left half",
       {{.areas = {across(0, 500)}}, {invert}},
       {{8, 32, 0}, {31, 32, 0}, {32, 32, 255}, {56, 32, 255}}},
      {"two areas",
       {{.areas = {across(0, 250), across(750, 1000)}}},
       {{8, 32, 255}, {56, 32, 255}, {32, 32, 0}}},
      {"moves with the clip",
       {.mask = {.areas = {across(0, 500)}}, .clip = aside},
       {{8, 32, 0}, {16, 32, 255}, {47, 32, 255}, {48, 32, 0}}},
      // The canvas shows 250 to 750 of the picture's width.
      {"cover",
       {.mask = {.areas = {across(0, 500)}}, .clip = cover, .width = 128},
       {{1, 32, 255}, {31, 32, 255}, {32, 32, 0}, {62, 32, 0}}},
      {"half way",
       {.mask = {.areas = {moving}}, .source_ms = 500},
       {{24, 32, 255}, {39, 32, 255}, {23, 32, 0}, {40, 32, 0}}},
      {"there until it goes", {.mask = {.areas = {leaving}}, .source_ms = 999}, {{17, 32, 255}}},
      {"gone", {.mask = {.areas = {leaving}}, .source_ms = 1000}, {{32, 32, 0}, {1, 1, 0}}},
      {"gone, inverted",
       {.mask = inverted(leaving), .source_ms = 1000},
       {{32, 32, 255}, {1, 1, 255}}},
      {"effect whose area is gone",
       {.mask = {.areas = {leaving}}, .effects = {invert}, .source_ms = 1000},
       {{32, 32, 255}, {1, 1, 255}}},
      {"flipped",
       {.mask = {.areas = {across(0, 250)}}, .clip = flipped},
       {{47, 32, 0}, {48, 32, 255}, {62, 32, 255}, {1, 32, 0}}},
  };
  for (const Row& row : rows) expect_seen(draw_masked(row.masked), row.seen, row.name);
}

TEST(Masks, TurnWithAFlippedPicture) {
  editor::MaskArea wide = area("rectangle", {{.x = 375, .y = 450, .width = 600, .height = 200}});
  wide.rotation_degrees = std::optional(editor::IntBetween<-360, 360>(30));
  editor::Clip flipped;
  flipped.flip_x = true;
  const Pixels usual = draw_masked({.mask = {.areas = {wide}}});
  const Pixels mirrored = draw_masked({.mask = {.areas = {wide}}, .clip = flipped});
  int white = 0;
  for (int y = 0; y < 64; ++y) {
    for (int x = 0; x < 64; ++x) {
      EXPECT_NEAR(usual.at(x, y).g, mirrored.at(63 - x, y).g, 3) << x << ", " << y;
      white += usual.at(x, y).g;
    }
  }
  EXPECT_NEAR(white / 255.0, 0.6 * 0.2 * 64 * 64, 12);  // as large as it says
  // Clockwise: the right end is lower. 16 to the right of the middle (24, 28.8) and 9 below it.
  EXPECT_NEAR(usual.at(38, 37).g, 255, 3);
  EXPECT_NEAR(usual.at(38, 20).g, 0, 3);
}

TEST(Masks, RoundTheCorners) {
  editor::MaskArea whole = across(0, 1000);
  whole.corner_percent = std::optional(editor::IntBetween<0, 50>(25));  // 16 pixels
  // The corner's circle has its middle at 16, 16: 2.5, 2.5 is 19.1 away from it, 6.5, 6.5 13.4.
  expect_seen(draw_masked({.mask = {.areas = {whole}}}),
              {{2, 2, 0}, {6, 6, 255}, {1, 20, 255}, {32, 1, 255}}, "round corners");
}

TEST(Masks, LetAGlowShineOverTheCutEdge) {
  const auto drawn = [](bool glows) {
    LayerPicture layer = layer_of(plain(235, 128, 128), {0, 0, 200, 200}, {});
    if (glows) layer.effects = now({effect("glow", {.amount = 100, .size = 50})});
    layer.mask = editor::mask_now({.areas = {across(0, 500)}}, layer.place, 0);
    return draw_layers(200, 200, {layer}).at(104, 100).g;
  };
  EXPECT_LE(drawn(false), 1);
  EXPECT_GT(drawn(true), 60);
}

/// An effect of several passes needs the picture from before its first one.
TEST(Masks, LimitEffectsOfSeveralPasses) {
  for (const char* name : {"blur", "glow", "sharpen"}) {
    const Settings strong{.amount = 100};
    LayerPicture layer = layer_of(pattern(), {0, 0, 64, 64}, {effect(name, strong)});
    const Pixels everywhere = draw_layers(64, 64, {layer});
    layer.effects.front().mask = editor::mask_now({.areas = {across(0, 500)}}, layer.place, 0);
    const Pixels left = draw_layers(64, 64, {layer});
    const Pixels without = draw_layers(64, 64, {layer_of(pattern(), {0, 0, 64, 64}, {})});
    for (const auto& [x, y] : {std::pair(5, 5), {25, 20}, {30, 50}}) {
      expect_near(left.at(x, y), everywhere.at(x, y), 1, std::string(name) + " inside");
    }
    for (const auto& [x, y] : {std::pair(33, 5), {45, 20}, {60, 50}}) {
      expect_near(left.at(x, y), without.at(x, y), 1, std::string(name) + " outside");
    }
  }
}

// --- persons (plan 31 §4.6) ---

/// An outline that was written and read like those that Vision finds. `value` is 0 to 1, by place.
editor::Picture outline_of(const std::function<double(int, int)>& value, int width = 64,
                           int height = 64) {
  static int count = 0;
  const auto path =
      std::filesystem::temp_directory_path() /
      ("outline-" + std::to_string(getpid()) + "-" + std::to_string(++count) + ".mp4");
  write_gray_video(
      path, width, height, {30, 1}, 1,
      [&](int, int x, int y) { return std::round(16 + 219 * value(x, y)); }, true);
  const editor::Picture picture = first_picture(path);
  std::filesystem::remove(path);
  return picture;
}
std::optional<editor::MaskNow> person(bool inverted = false) {
  editor::Mask mask{.areas = {{.shape = editor::MaskShape::make<"person">(), .places = {}}}};
  if (inverted) mask.inverted = std::optional(true);
  return editor::mask_now(mask, {}, 0);
}
double left_half(int x, int) { return x < 32 ? 1 : 0; }

TEST(Persons, AreCutOutOfThePicture) {
  const editor::Picture left = outline_of(left_half);
  const auto draw = [&](const editor::Clip& clip, int width, bool inverted) {
    return draw_layers(64, 64,
                       {{.place = editor::placement_of(clip, width, 64, 64, 64, 0),
                         .picture = still(width, 64, 255, 255, 255, 255),
                         .mask = person(inverted),
                         .person = left}});
  };
  editor::Clip flipped, cover, turned;
  flipped.flip_x = true;
  cover.fit = std::optional(editor::ClipFit::make<"cover">());
  turned.rotation_degrees = editor::RotationDegrees(90);
  const std::vector<Seen> seen = {{8, 8, 255}, {29, 32, 255}, {34, 32, 0}, {60, 60, 0}};
  expect_seen(draw({}, 64, false), seen, "plain");
  expect_seen(draw({}, 64, true), {{8, 8, 0}, {29, 32, 0}, {34, 32, 255}, {60, 60, 255}},
              "inverted");
  expect_seen(draw(flipped, 64, false), {{8, 8, 0}, {29, 32, 0}, {34, 32, 255}, {60, 60, 255}},
              "flipped");
  // The outline covers all of the wide picture, of which the middle is to be seen.
  expect_seen(draw(cover, 128, false), seen, "cover");
  // Clockwise: what was left is at the top.
  expect_seen(draw(turned, 64, false), {{8, 8, 255}, {32, 29, 255}, {32, 34, 0}, {60, 60, 0}},
              "turned");
}

TEST(Persons, HaveASoftEdgeOnlyInTheMiddle) {
  // Three flat fields, read where the encoder has no edge.
  const editor::Picture three =
      outline_of([](int x, int) { return x < 64    ? 0.3
                                         : x < 128 ? 0.5
                                                   : 0.7; }, 192, 64);
  const Pixels pixels = draw_layers(192, 64,
                                    {{.place = placed({0, 0, 192, 64}),
                                      .picture = still(64, 64, 255, 255, 255, 255),
                                      .mask = person(),
                                      .person = three}});
  EXPECT_NEAR(pixels.at(32, 32).g, 0, 6);
  EXPECT_NEAR(pixels.at(96, 32).g, 128, 6);
  EXPECT_NEAR(pixels.at(160, 32).g, 255, 6);
}

/// The outline is upright, whatever way the video is stored and whatever its shape.
TEST(Persons, FitAPhoneVideo) {
  editor::VideoDecoder decoder(kMedia / "rotated.mp4");
  ASSERT_NE(decoder.rotation(), 0);
  const editor::Picture corner =
      outline_of([](int x, int y) { return x < 32 && y >= 64 ? 1 : 0; }, 64, 128);
  LayerPicture layer{.place = placed({0, 0, 90, 160}),
                     .rotation = decoder.rotation(),
                     .picture = *decoder.next(),
                     .mask = person(),
                     .person = corner};
  const Pixels cut = draw_layers(90, 160, {layer});
  layer.mask.reset();
  layer.person.reset();
  const Pixels whole = draw_layers(90, 160, {layer});
  // Red is at the bottom of the upright picture.
  EXPECT_GT(whole.at(20, 150).r, 100);
  for (const auto& [x, y] : {std::pair(5, 90), {20, 150}, {40, 120}}) {
    expect_near(cut.at(x, y), whole.at(x, y), 3, "left below");
  }
  for (const auto& [x, y] : {std::pair(50, 150), {20, 70}, {80, 10}}) {
    expect_near(cut.at(x, y), {0, 0, 0}, 3, "elsewhere");
  }
}

TEST(Persons, KeepABlurOffThem) {
  const Settings strong{.amount = 100};
  LayerPicture layer = layer_of(pattern(), {0, 0, 64, 64}, {effect("blur", strong)});
  const Pixels everywhere = draw_layers(64, 64, {layer});
  layer.effects.front().mask = person(true);
  layer.person = outline_of(left_half);
  const Pixels behind = draw_layers(64, 64, {layer});
  const Pixels without = draw_layers(64, 64, {layer_of(pattern(), {0, 0, 64, 64}, {})});
  for (const auto& [x, y] : {std::pair(5, 5), {25, 20}, {28, 50}}) {
    expect_near(behind.at(x, y), without.at(x, y), 1, "the person");
  }
  for (const auto& [x, y] : {std::pair(36, 5), {45, 20}, {60, 50}}) {
    expect_near(behind.at(x, y), everywhere.at(x, y), 1, "the background");
  }
}

/// EFFECT_PICTURES=<folder> keeps a picture of each effect, to look at. EFFECT_SOURCE=<video>.
TEST(Effects, AreAllVisible) {
  const char* folder = std::getenv("EFFECT_PICTURES");
  const char* source = std::getenv("EFFECT_SOURCE");
  const editor::Picture picture = source ? first_picture(source) : pattern();
  const auto drawn = [&](std::vector<editor::Effect> effects) {
    Offscreen target(960, 540);
    LayerPicture layer = layer_of(picture, {0, 0, 960, 540}, std::move(effects));
    layer.source_ms = 1200;
    return target.draw({.width = 960, .height = 540, .layers = {layer}});
  };
  const QByteArray usual = drawn({});
  for (const editor::EffectKind& kind : editor::effect_kinds()) {
    const QByteArray bytes = drawn({effect(kind.type)});
    EXPECT_NE(bytes, usual) << kind.type;
    if (!folder) continue;
    QImage(reinterpret_cast<const uchar*>(bytes.constData()), 960, 540, QImage::Format_RGBX8888)
        .save(QString::fromStdString(std::string(folder) + "/" + kind.type + ".png"));
  }
}

TEST(Drawing, DissolvesAndFlashes) {
  const LayerPicture grey{.place = placed({0, 0, 64, 64}), .picture = plain(126, 128, 128)};
  LayerPicture red{.place = placed({0, 0, 64, 64}), .picture = plain(88, 113, 195)};
  red.place.opacity = 0.5;
  Offscreen target(64, 64);
  const auto draw = [&](decltype(PreviewFrame::layers) layers) {
    return Pixels(target.draw({.width = 64, .height = 64, .layers = std::move(layers)}), 64)
        .at(32, 32);
  };
  const Colour half = draw({grey, red});
  EXPECT_NEAR(half.r, 166, 3);
  EXPECT_NEAR(half.g, 90, 3);
  const Colour flash = draw({grey, editor::SolidLayer{.color = "#FFFFFF", .opacity = 0.5}});
  EXPECT_NEAR(flash.r, 192, 3);
  EXPECT_NEAR(draw({grey, editor::SolidLayer{.color = "#000000", .opacity = 0.75}}).r, 32, 3);
  // Two tracks can dip at once.
  EXPECT_NEAR(draw({editor::SolidLayer{.color = "#FFFFFF", .opacity = 0.5},
                    editor::SolidLayer{.color = "#FFFFFF", .opacity = 0.5}})
                  .r,
              191, 3);
}

// --- transitions (plan 27 §4.4) ---

constexpr Colour kGreyPicture{128, 128, 128};
constexpr Colour kRedPicture{204, 51, 51};

LayerPicture grey_picture() {
  return {.place = placed({0, 0, 64, 64}), .picture = plain(126, 128, 128)};
}
LayerPicture red_picture() {
  return {.place = placed({0, 0, 64, 64}), .picture = plain(88, 113, 195)};
}

/// From grey to red.
editor::TransitionPicture between(const std::string& type, double progress, double angle = 0) {
  const auto kind =
      std::ranges::find(editor::transition_kinds(), type, &editor::TransitionKind::type);
  return {.before = grey_picture(),
          .after = red_picture(),
          .code = kind->code,
          .progress = progress,
          .angle = angle};
}

Pixels draw_layers(decltype(PreviewFrame::layers) layers) {
  Offscreen target(64, 64);
  return {target.draw({.width = 64, .height = 64, .layers = std::move(layers)}), 64};
}

TEST(Transitions, BeginAndEndWithOnePicture) {
  int drawn = 0;
  for (const editor::TransitionKind& kind : editor::transition_kinds()) {
    if (kind.code == 0) continue;
    SCOPED_TRACE(kind.type);
    ++drawn;
    const Pixels before = draw_layers({between(kind.type, 0, kind.angle)});
    const Pixels after = draw_layers({between(kind.type, 1, kind.angle)});
    for (int y = 0; y < 64; y += 7) {
      for (int x = 0; x < 64; x += 7) {
        expect_colour(before.at(x, y), kGreyPicture);
        expect_colour(after.at(x, y), kRedPicture);
      }
    }
    expect_colour(after.at(63, 63), kRedPicture);
  }
  EXPECT_EQ(drawn, 14);
}

TEST(Transitions, MoveAsPlanned) {
  struct Row {
    std::string type;
    double angle, progress;
    int x, y;
    Colour expected;
  };
  const std::vector<Row> rows = {
      {"wipe", 0, 0.5, 10, 32, kRedPicture},
      {"wipe", 0, 0.5, 54, 32, kGreyPicture},
      {"wipe", 90, 0.5, 32, 10, kRedPicture},
      {"wipe", 90, 0.5, 32, 54, kGreyPicture},
      {"clock_wipe", 0, 0.25, 48, 16, kRedPicture},
      {"clock_wipe", 0, 0.25, 16, 32, kGreyPicture},
      {"iris", 0, 0.5, 32, 32, kRedPicture},
      {"iris", 0, 0.5, 1, 1, kGreyPicture},
      {"iris", 0, 0.5, 62, 62, kGreyPicture},
      {"barn_doors", 0, 0.5, 32, 32, kRedPicture},
      {"barn_doors", 0, 0.5, 4, 32, kGreyPicture},
      {"push", 180, 0.5, 10, 32, kGreyPicture},
      {"push", 180, 0.5, 54, 32, kRedPicture},
      {"slide", 0, 0.5, 10, 32, kRedPicture},
      {"slide", 0, 0.5, 54, 32, kGreyPicture},
      {"film_dissolve", 0, 0.5, 32, 32, {172, 100, 100}},
      {"flash", 0, 0.5, 32, 32, {255, 255, 255}},
  };
  for (const Row& row : rows) {
    SCOPED_TRACE(row.type + " at " + std::to_string(row.x) + ", " + std::to_string(row.y));
    expect_colour(draw_layers({between(row.type, row.progress, row.angle)}).at(row.x, row.y),
                  row.expected);
  }
}

/// The opacity comes after the effects, or a glow would jump when the transition begins.
TEST(Transitions, BeginAsTheClipLooksWithoutThem) {
  LayerPicture layer = red_picture();
  layer.place.opacity = 0.5;
  layer.effects = {
      editor::layer_effect(editor::Effect{.type = editor::EffectType::make<"glow">()}, 0)};
  editor::TransitionPicture transition = between("wipe", 0);
  transition.before = layer;
  const Colour alone = draw_layers({layer}).at(32, 32);
  const Colour mixed = draw_layers({transition}).at(32, 32);
  EXPECT_NEAR(alone.r, mixed.r, 1);
  EXPECT_NEAR(alone.g, mixed.g, 1);
  EXPECT_NEAR(alone.b, mixed.b, 1);
}

TEST(Transitions, ShowWhatIsBelowWhereThereIsNoPicture) {
  editor::TransitionPicture missing = between("wipe", 0.5);
  missing.before.reset();
  const Pixels half = draw_layers({missing});
  expect_colour(half.at(10, 32), kRedPicture);
  expect_colour(half.at(54, 32), kBlack);

  editor::TransitionPicture small = between("wipe", 0.5);
  small.before->place = small.after->place = placed({16, 16, 32, 32});
  const Pixels over_nothing = draw_layers({small});
  expect_colour(over_nothing.at(20, 32), kRedPicture);
  expect_colour(over_nothing.at(44, 32), kGreyPicture);
  expect_colour(over_nothing.at(4, 32), kBlack);
  const LayerPicture below{.place = placed({0, 0, 64, 64}), .picture = still(8, 8, 255, 0, 0, 255)};
  const Pixels over_blue = draw_layers({below, small});
  expect_colour(over_blue.at(4, 32), {0, 0, 255});
  expect_colour(over_blue.at(60, 60), {0, 0, 255});
  expect_colour(over_blue.at(20, 32), kRedPicture);
}

/// Of both sides only the left half is a person (plan 31).
TEST(Transitions, MixPersonsThatAreCutOut) {
  editor::TransitionPicture push = between("push", 0.5, 180);
  for (auto* side : {&push.before, &push.after}) {
    (*side)->mask = person();
    (*side)->person = outline_of(left_half);
  }
  // Half way, each side is moved by half the width: of the grey one the right half is seen at the
  // left, and of the red one the left half at the right.
  const Pixels pixels = draw_layers({push});
  expect_colour(pixels.at(16, 32), kBlack);
  expect_colour(pixels.at(48, 32), kRedPicture);
  editor::TransitionPicture wipe = between("wipe", 0.25);
  wipe.before->mask = person();
  wipe.before->person = outline_of(left_half);
  const Pixels wiped = draw_layers({wipe});
  expect_colour(wiped.at(5, 32), kRedPicture);
  expect_colour(wiped.at(26, 32), kGreyPicture);
  expect_colour(wiped.at(50, 32), kBlack);
}

TEST(Transitions, OfTwoTracksDoNotMix) {
  editor::TransitionPicture left = between("wipe", 0.5);
  left.before->place = left.after->place = placed({0, 0, 32, 64});
  editor::TransitionPicture right = between("push", 1);
  right.before->place = right.after->place = placed({32, 0, 32, 64});
  const Pixels pixels = draw_layers({left, right});
  expect_colour(pixels.at(10, 32), kRedPicture);
  expect_colour(pixels.at(50, 32), kRedPicture);
}

TEST(Drawing, CoversWithTheMiddleOfAPicture) {
  Offscreen target(180, 180);
  LayerPicture layer = whole();
  layer.place = placed({-70, 0, 320, 180});
  const Pixels shifted(target.draw({.width = 180, .height = 180, .layers = {layer}}), 180);
  layer.place = placed({0, 0, 180, 180});
  layer.place.across = 180 / 320.0;
  layer.place.left = 70 / 320.0;
  const Pixels covered(target.draw({.width = 180, .height = 180, .layers = {layer}}), 180);
  for (const int x : {3, 60, 90, 176}) {
    EXPECT_NEAR(sum(covered.at(x, 100)), sum(shifted.at(x, 100)), 12) << x;
  }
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
                     .layers = {LayerPicture{placed(all), decoder.rotation(), *decoder.next()}}}),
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

/// A phone held upright stores its video lying down. Its own turn and the clip's add up.
TEST(Drawing, ScalesAndTurnsVideosThatAreStoredTurned) {
  editor::VideoDecoder decoder(kMedia / "rotated.mp4");
  LayerPicture layer{placed({120, 20, 60, 100}), decoder.rotation(), *decoder.next()};
  Offscreen target(300, 140);
  const auto draw = [&] {
    return Pixels(target.draw({.width = 300, .height = 140, .layers = {layer}}), 300);
  };
  const auto is_red = [](const Colour& c) { return c.r > 2 * c.g && c.r > 2 * c.b; };
  // Red is at the bottom of the upright picture.
  const Pixels upright = draw();
  EXPECT_TRUE(is_red(upright.at(150, 110)));
  EXPECT_FALSE(is_red(upright.at(150, 30)));
  EXPECT_TRUE(upright.is_black(110, 70));
  // Turned clockwise about (150, 70), the bottom is on the left.
  layer.place.rotation = 90;
  const Pixels turned = draw();
  EXPECT_TRUE(is_red(turned.at(110, 70)));
  EXPECT_FALSE(is_red(turned.at(190, 70)));
  EXPECT_TRUE(turned.is_black(150, 30));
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

TEST(Drawing, ScalesTextAboutItsMiddle) {
  Offscreen target(1920, 1080);
  const auto drawn = [&](const std::string& content, std::optional<double> scale) {
    TextLayer layer = text(content, "center");
    layer.scale = scale;
    return Pixels(target.draw({.width = 1920, .height = 1080, .layers = {layer}}), 1920)
        .bright(1080);
  };
  const editor::Rect usual = drawn("H", std::nullopt);
  for (const double scale : {0.5, 1.0, 3.0}) {
    const editor::Rect scaled = drawn("H", scale);
    EXPECT_NEAR(scaled.height, usual.height * scale, 2) << scale;
    EXPECT_NEAR(scaled.width, usual.width * scale, 2) << scale;
    EXPECT_NEAR(scaled.x + scaled.width / 2.0, usual.x + usual.width / 2.0, 2) << scale;
    EXPECT_NEAR(scaled.y + scaled.height / 2.0, usual.y + usual.height / 2.0, 2) << scale;
  }
  // Wider than the canvas: one picture serves both scales, and has what only the smaller one shows.
  const std::string wide(60, 'H');
  TextLayer layer = text(wide, "center");
  layer.scale = 0.95;
  const double zoom = editor::text_zoom(layer);
  layer.scale = 0.55;
  EXPECT_EQ(editor::text_zoom(layer), zoom);
  const editor::Rect cut = drawn(wide, 0.95);
  EXPECT_LT(cut.x, 40);
  EXPECT_GT(cut.width, 1850);
  const editor::Rect whole_text = drawn(wide, 0.55);
  const editor::Rect half = drawn(wide, 0.5);
  EXPECT_GT(whole_text.x, 40);
  EXPECT_NEAR(whole_text.width, half.width * 1.1, 4);
}

TEST(Drawing, GivesEqualTextsTheirOwnOpacity) {
  Offscreen target(1920, 1080);
  TextLayer faint = text("H", "center");
  faint.opacity = 0.2;
  TextLayer half = faint;
  half.opacity = 0.5;
  const editor::Rect letter =
      Pixels(target.draw({.width = 1920, .height = 1080, .layers = {text("H", "center")}}), 1920)
          .bright(1080);
  const Pixels both(target.draw({.width = 1920, .height = 1080, .layers = {faint, half}}), 1920);
  // In the left stem: 0.2 of white, half covered by white again.
  EXPECT_NEAR(both.at(letter.x + 3, letter.y + 10).g, 0.6 * 255, 3);
}

TEST(Drawing, DarkensBehindTextWithABackground) {
  const editor::Picture picture = first_picture(kMedia / "footage.mkv");
  Offscreen target(320, 180);
  const auto brightness = [&](bool background) {
    PreviewFrame frame{.width = 320,
                       .height = 180,
                       .layers = {LayerPicture{placed({0, 0, 320, 180}), 0, picture},
                                  text("....", "center", background)}};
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

// --- the look of texts (plan 23) ---

TextLayer styled(const std::string& content, const nlohmann::json& style) {
  return {.item_id = "x",
          .text = content,
          .style = rfl::json::read<editor::TextStyle>(style.dump()).value()};
}

/// The smallest area with all pixels for which `wanted` holds; empty if there are none.
editor::Rect area_of(const Pixels& pixels, int width, int height, auto wanted) {
  int left = width, top = height, right = -1, bottom = -1;
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      if (!wanted(pixels.at(x, y))) continue;
      left = std::min(left, x);
      right = std::max(right, x);
      top = std::min(top, y);
      bottom = std::max(bottom, y);
    }
  }
  return {left, top, right - left + 1, bottom - top + 1};
}
bool is_pure_red(Colour c) { return c.r > 200 && c.g < 60 && c.b < 60; }
bool is_pure_blue(Colour c) { return c.b > 200 && c.g < 60 && c.r < 60; }

TEST(TextLook, OutlineLiesAroundTheLetters) {
  Offscreen target(1920, 1080);
  const auto draw = [&](const nlohmann::json& style) {
    return Pixels(target.draw({.width = 1920, .height = 1080, .layers = {styled("H", style)}}),
                  1920);
  };
  const editor::Rect letter = draw({{"position", "center"}, {"font_size", 200}}).bright(1080);
  const Pixels lined = draw({{"position", "center"},
                             {"font_size", 200},
                             {"outline_percent", 10},
                             {"outline_color", "#FF0000"}});
  // 10 % of 200 px on every side, and the letter itself stays where it was.
  const editor::Rect line = area_of(lined, 1920, 1080, is_pure_red);
  EXPECT_NEAR(line.x, letter.x - 20, 2);
  EXPECT_NEAR(line.y, letter.y - 20, 2);
  EXPECT_NEAR(line.width, letter.width + 40, 3);
  const editor::Rect same = lined.bright(1080);
  EXPECT_NEAR(same.x, letter.x, 1);
  EXPECT_NEAR(same.width, letter.width, 2);
}

TEST(TextLook, HighlightsOnlyTheWordThatIsSaid) {
  Offscreen target(1920, 1080);
  TextLayer layer = styled("HH MM HH", {{"position", "center"},
                                        {"font_size", 120},
                                        {"highlight_color", "#FF0000"},
                                        {"highlight_box_color", "#0000FF"}});
  const auto draw = [&] {
    return Pixels(target.draw({.width = 1920, .height = 1080, .layers = {layer}}), 1920);
  };
  const auto is_white = [](Colour c) { return c.r > 200 && c.g > 200 && c.b > 200; };
  EXPECT_EQ(area_of(draw(), 1920, 1080, is_pure_red).width, -1920);  // no word is said yet
  layer.word = 1;
  const Pixels middle = draw();
  const editor::Rect word = area_of(middle, 1920, 1080, is_pure_red);
  const editor::Rect box = area_of(middle, 1920, 1080, is_pure_blue);
  EXPECT_NEAR(word.x + word.width / 2.0, 960, 6);
  EXPECT_LT(box.x, word.x);
  EXPECT_GT(box.x + box.width, word.x + word.width);
  // Its neighbours are white, on both sides of the box.
  const editor::Rect others = area_of(middle, 1920, 1080, is_white);
  EXPECT_LT(others.x + 100, box.x);
  EXPECT_GT(others.x + others.width, box.x + box.width + 100);
  for (int y = word.y; y < word.y + word.height; y += 5) {
    for (int x = word.x; x < word.x + word.width; x += 3) EXPECT_FALSE(is_white(middle.at(x, y)));
  }
}

TEST(TextLook, TurnsAWideTextOnAHighCanvas) {
  Offscreen target(1080, 1920);
  const auto drawn = [&](int degrees, int size) {
    return Pixels(target.draw(
                      {.width = 1080,
                       .height = 1920,
                       .layers = {styled(std::string(20, 'H'), {{"position", "center"},
                                                                {"font_size", size},
                                                                {"rotation_degrees", degrees}})}}),
                  1080)
        .bright(1920);
  };
  const editor::Rect small = drawn(0, 64);  // all of it fits
  const int size = static_cast<int>(std::lround(64 * 1500.0 / small.width));
  const editor::Rect turned = drawn(90, size);
  EXPECT_NEAR(turned.height, 1500, 25);
  EXPECT_NEAR(turned.y, 210, 15);
  EXPECT_NEAR(turned.y + turned.height, 1710, 15);
  EXPECT_NEAR(turned.x + turned.width / 2.0, 540, 4);
  EXPECT_LT(turned.width, 120);
}

TEST(TextLook, MovementsUseTheSameImage) {
  Offscreen target(1920, 1080);
  TextLayer layer = styled("H", {{"position", "center"}, {"enter", "rise"}});
  const auto draw = [&] {
    return Pixels(target.draw({.width = 1920, .height = 1080, .layers = {layer}}), 1920)
        .bright(1080);
  };
  layer.motion = {.opacity = 0.9, .rise = 0.05};
  const editor::Rect low = draw();
  layer.motion = {};
  const editor::Rect there = draw();
  EXPECT_NEAR(low.y - there.y, 54, 1);
  EXPECT_EQ(target.texts_painted(), 1);
  layer.motion.letters = 0;
  draw();
  EXPECT_EQ(target.texts_painted(), 2);
}

TEST(TextLook, ShowsTheFirstLettersWhereTheyWillStay) {
  Offscreen target(1920, 1080);
  TextLayer layer = styled("HH HH", {{"position", "center"}, {"enter", "type"}});
  const auto draw = [&] {
    return Pixels(target.draw({.width = 1920, .height = 1080, .layers = {layer}}), 1920)
        .bright(1080);
  };
  const editor::Rect all = draw();
  layer.motion.letters = 2;
  const editor::Rect two = draw();
  layer.motion = {.words = 1};
  const editor::Rect word = draw();
  EXPECT_NEAR(two.x, all.x, 1);
  EXPECT_LT(two.width, all.width / 2);
  EXPECT_EQ(word.width, two.width);
}

}  // namespace
