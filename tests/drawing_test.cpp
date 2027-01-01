// Drawing frames with the GPU, without a window.
#include <gtest/gtest.h>

#include <QGuiApplication>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <map>
#include <memory>
#include <thread>

#include "document/effects.hpp"
#include "engine/drawing/offscreen.hpp"
#include "engine/drawing/text_painter.hpp"
#include "engine/preview.hpp"
#include "engine/video/video_decoder.hpp"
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

LayerPicture layer_of(const editor::Picture& picture, const editor::Rect& rect,
                      std::vector<editor::Effect> effects) {
  return {.place = placed(rect), .picture = picture, .effects = std::move(effects)};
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
                         .effects = std::move(effects)}});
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
  const Colour flash = draw({grey, editor::SolidLayer{.white = true, .opacity = 0.5}});
  EXPECT_NEAR(flash.r, 192, 3);
  EXPECT_NEAR(draw({grey, editor::SolidLayer{.white = false, .opacity = 0.75}}).r, 32, 3);
  // Two tracks can dip at once.
  EXPECT_NEAR(draw({editor::SolidLayer{.white = true, .opacity = 0.5},
                    editor::SolidLayer{.white = true, .opacity = 0.5}})
                  .r,
              191, 3);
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
