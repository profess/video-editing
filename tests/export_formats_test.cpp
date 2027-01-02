// Every kind of export, read back with FFmpeg's libraries (plan 26 §4.8). `export_test.cpp` has
// what all exports share.
#include <gtest/gtest.h>
#include <unistd.h>

#include <QGuiApplication>
#include <QImage>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <thread>

#include "engine/drawing/offscreen.hpp"
#include "engine/preview.hpp"
#include "engine/sound/mixer.hpp"
#include "engine/video/video_decoder.hpp"
#include "export/export_video.hpp"
#include "media/libav.hpp"
#include "media/media_file.hpp"
#include "support.hpp"

namespace {

namespace fs = std::filesystem;
using editor::ExportOptions;
using nlohmann::json;
using Kind = ExportOptions::Kind;
using Codec = ExportOptions::Codec;
using Captions = ExportOptions::Captions;

const fs::path kMedia = fs::path(FIXTURES_DIR) / "media";

class Application : public testing::Environment {
  void SetUp() override {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    static int count = 1;
    static char name[] = "export_format_tests";
    static char* arguments[] = {name};
    new QGuiApplication(count, arguments);  // never deleted: Qt can't be taken down after main()
  }
};
const auto* const kApplication = testing::AddGlobalTestEnvironment(new Application);

/// What a file holds, as FFmpeg sees it.
struct Written {
  struct Packet {
    std::int64_t start_ms = 0;
    std::int64_t duration_ms = 0;
    std::string data;
  };
  editor::av::Input input;
  std::map<AVMediaType, std::vector<Packet>> packets;

  explicit Written(const fs::path& path) : input(editor::av::open(path)) {
    const editor::av::Packet packet(av_packet_alloc());
    while (av_read_frame(input.get(), packet.get()) >= 0) {
      const AVStream& stream = *input->streams[packet->stream_index];
      const auto ms = [&](std::int64_t t) { return av_rescale_q(t, stream.time_base, {1, 1000}); };
      packets[stream.codecpar->codec_type].push_back(
          {ms(packet->pts), ms(packet->duration),
           std::string(reinterpret_cast<const char*>(packet->data),
                       static_cast<std::size_t>(packet->size))});
      av_packet_unref(packet.get());
    }
  }
  const AVStream* stream(AVMediaType type) const {
    for (unsigned i = 0; i < input->nb_streams; ++i) {
      if (input->streams[i]->codecpar->codec_type == type) return input->streams[i];
    }
    return nullptr;
  }
  /// The texts of a caption track that aren't empty, each with its time.
  std::vector<std::string> captions() const {
    std::vector<std::string> lines;
    const auto found = packets.find(AVMEDIA_TYPE_SUBTITLE);
    if (found == packets.end()) return lines;
    for (const Packet& packet : found->second) {
      if (packet.data.size() <= 2) continue;  // nothing is shown
      EXPECT_EQ(packet.data[0] * 256 + packet.data[1], static_cast<int>(packet.data.size()) - 2);
      lines.push_back(std::to_string(packet.start_ms) + "-" +
                      std::to_string(packet.start_ms + packet.duration_ms) + " " +
                      packet.data.substr(2));
    }
    return lines;
  }
};

class Format : public testing::Test {
 protected:
  void SetUp() override {
    folder = fs::temp_directory_path() / ("export-format-test-" + std::to_string(getpid()));
    fs::remove_all(folder);
    fs::create_directories(folder);
    for (const char* name : {"footage.mkv", "sound.m4a"}) {
      const editor::MediaFacts facts = editor::probe(kMedia / name);
      request.assets.push_back({.id = name,
                                .duration_ms = facts.duration_ms,
                                .width = facts.width,
                                .height = facts.height,
                                .fps_num = facts.fps_num,
                                .fps_den = std::max(facts.fps_den, 1),
                                .has_audio = facts.has_audio,
                                .original_filename = name,
                                .has_video = facts.has_video});
      request.files[name] = kMedia / name;
    }
    use(320, 180);
  }
  void TearDown() override { fs::remove_all(folder); }

  /// 3 s at 60 fps: footage, a title over it from 0.5 to 1.5 s, and sound from 0.5 s on.
  void use(int width, int height) {
    json document = json::parse(R"({"tracks": [
      {"kind": "video", "id": "main", "name": "Main", "muted": true, "clips": [
        {"id": "c1", "asset_id": "footage.mkv", "timeline_start_ms": 0,
         "source_in_ms": 0, "source_out_ms": 3000}]},
      {"kind": "overlay", "id": "text", "name": "Text", "items": [
        {"id": "t1", "text": "Hello", "timeline_start_ms": 500, "duration_ms": 1000,
         "style": {"font_size": 60, "position": "center"}}]},
      {"kind": "audio", "id": "audio", "name": "Audio", "clips": [
        {"id": "c4", "asset_id": "sound.m4a", "timeline_start_ms": 500,
         "source_in_ms": 0, "source_out_ms": 2500}]}]})");
    document["settings"] = {{"width", width}, {"height", height}, {"fps", 60}};
    request.document = parse(document);
  }
  /// One colour for half a second, without sound.
  void use_colour(const char* colour) {
    json document = json::parse(R"({"settings": {"width": 320, "height": 180, "fps": 30},
      "tracks": [
        {"kind": "video", "id": "main", "name": "Main"},
        {"kind": "overlay", "id": "shapes", "name": "Shapes", "shapes": [
          {"id": "s1", "shape": "rectangle", "timeline_start_ms": 0, "duration_ms": 500,
           "style": {"width_percent": 100, "height_percent": 100}}]}]})");
    document["tracks"][1]["shapes"][0]["style"]["color"] = colour;
    request.document = parse(document);
  }

  fs::path save(const std::string& name, const ExportOptions& options = {}) {
    request.options = options;
    request.output = folder / (name + "." + editor::extension_of(options));
    EXPECT_TRUE(editor::export_video(request, [](double) { return true; }));
    EXPECT_FALSE(fs::exists(request.output.string() + ".part"));
    return request.output;
  }

  /// Like the preview at a time.
  QByteArray previewed(editor::Ms at, int width, int height) {
    editor::Preview preview([] {});
    preview.set_project(request.document, request.assets, request.files);
    preview.show(at);
    editor::PreviewFrame shown = preview.current();
    while (!shown.exact) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      shown = preview.current();
    }
    return editor::Offscreen(width, height).draw(shown);
  }

  fs::path folder;
  editor::ExportRequest request;
};

QByteArray pixels_of(const editor::Picture& picture, int width, int height) {
  const auto all = editor::placed({0, 0, width, height});
  return editor::Offscreen(width, height)
      .draw({.width = width, .height = height, .layers = {editor::LayerPicture{all, 0, picture}}});
}

QByteArray frame_of(const fs::path& film, int number, int width, int height) {
  editor::VideoDecoder decoder(film);
  for (int i = 0; i < number; ++i) decoder.next();
  const auto picture = decoder.next();
  if (!picture) throw std::runtime_error("no such frame");
  return pixels_of(*picture, width, height);
}

double difference(const QByteArray& a, const QByteArray& b) {
  EXPECT_EQ(a.size(), b.size());
  double sum = 0;
  for (qsizetype i = 0; i < a.size(); ++i) {
    if (i % 4 == 3) continue;
    sum += std::abs(static_cast<unsigned char>(a[i]) - static_cast<unsigned char>(b[i]));
  }
  return sum / (static_cast<double>(a.size()) * 3 / 4);
}

/// Each pixel is the mean of four.
QByteArray halved(const QByteArray& large, int width, int height) {
  QByteArray small(qsizetype{width} * height * 4, 0);
  const auto at = [&](int x, int y, int c) {
    return static_cast<unsigned char>(large[(qsizetype{y} * width * 2 + x) * 4 + c]);
  };
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      for (int c = 0; c < 4; ++c) {
        const int sum = at(2 * x, 2 * y, c) + at(2 * x + 1, 2 * y, c) + at(2 * x, 2 * y + 1, c) +
                        at(2 * x + 1, 2 * y + 1, c);
        small[(qsizetype{y} * width + x) * 4 + c] = static_cast<char>(sum / 4);
      }
    }
  }
  return small;
}

TEST_F(Format, CanBeAPartOfTheProject) {
  const fs::path whole = save("whole");
  const fs::path part = save("part", {.range = std::pair{1000, 2000}});
  EXPECT_EQ(editor::VideoDecoder::all_times(whole).size(), 180U);
  EXPECT_EQ(editor::VideoDecoder::all_times(part).size(), 60U);
  EXPECT_LT(difference(frame_of(part, 0, 320, 180), frame_of(whole, 60, 320, 180)), 4);
  const Written file(part);
  const AVStream& sound = *file.stream(AVMEDIA_TYPE_AUDIO);
  EXPECT_NEAR(static_cast<double>(av_rescale_q(sound.duration, sound.time_base, {1, 48'000})),
              48'000, 1024);
}

struct CodecCase {
  Codec codec;
  const char* name;
  AVCodecID id;
  const char* tag;
};
void PrintTo(const CodecCase& codec, std::ostream* out) { *out << codec.name; }
class Codecs : public Format, public testing::WithParamInterface<CodecCase> {};

TEST_P(Codecs, AreReadByFfmpeg) {
  use_colour("#FF0000");
  const fs::path path = save("film", {.codec = GetParam().codec});
  const Written file(path);
  const AVCodecParameters& facts = *file.stream(AVMEDIA_TYPE_VIDEO)->codecpar;
  EXPECT_EQ(facts.codec_id, GetParam().id);
  EXPECT_EQ(facts.codec_tag,
            MKTAG(GetParam().tag[0], GetParam().tag[1], GetParam().tag[2], GetParam().tag[3]));
  EXPECT_EQ(facts.width, 320);
  EXPECT_EQ(facts.height, 180);
  EXPECT_EQ(facts.color_space, AVCOL_SPC_BT709);
  EXPECT_EQ(file.stream(AVMEDIA_TYPE_AUDIO)->codecpar->codec_id,
            GetParam().codec == Codec::prores ? AV_CODEC_ID_PCM_S24LE : AV_CODEC_ID_AAC);
  EXPECT_EQ(file.packets.at(AVMEDIA_TYPE_VIDEO).size(), 15U);
  const QByteArray pixels = frame_of(path, 7, 320, 180);
  const auto* middle =
      reinterpret_cast<const unsigned char*>(pixels.constData()) + 4 * (90 * 320 + 160);
  EXPECT_NEAR(middle[0], 255, 6);
  EXPECT_NEAR(middle[1], 0, 6);
  EXPECT_NEAR(middle[2], 0, 6);
}

INSTANTIATE_TEST_SUITE_P(, Codecs,
                         testing::Values(CodecCase{Codec::h264, "H264", AV_CODEC_ID_H264, "avc1"},
                                         CodecCase{Codec::hevc, "HEVC", AV_CODEC_ID_HEVC, "hvc1"},
                                         CodecCase{Codec::prores, "ProRes", AV_CODEC_ID_PRORES,
                                                   "apch"}),
                         [](const auto& info) { return std::string(info.param.name); });

TEST_F(Format, HasThreeQualities) {
  std::vector<std::uintmax_t> sizes;
  for (const auto quality : {ExportOptions::Quality::small, ExportOptions::Quality::normal,
                             ExportOptions::Quality::high}) {
    sizes.push_back(
        fs::file_size(save("film", {.quality = quality, .range = std::pair{500, 1000}})));
  }
  EXPECT_LT(sizes[0], sizes[1]);
  EXPECT_LT(sizes[1], sizes[2]);
}

TEST_F(Format, CanBeSmallerOrLarger) {
  use(1280, 720);
  const auto options = [](int side) {
    return ExportOptions{.short_side = side, .range = std::pair{1000, 1100}};
  };
  const QByteArray usual = frame_of(save("usual", options(0)), 2, 1280, 720);
  const QByteArray small = frame_of(save("small", options(360)), 2, 640, 360);
  EXPECT_LT(difference(small, halved(usual, 640, 360)), 3);
  const fs::path large = save("large", options(1440));
  EXPECT_EQ(editor::probe(large).width, 2560);
  EXPECT_LT(difference(halved(frame_of(large, 2, 2560, 1440), 1280, 720), usual), 3);
}

TEST_F(Format, KeepsFineLinesWhenSmaller) {
  // A grid of lines one pixel wide. Every output pixel must get its share of them.
  json shapes = json::array();
  for (int i = 0; i < 64; ++i) {
    shapes.push_back({{"id", "s" + std::to_string(i)},
                      {"shape", "rectangle"},
                      {"timeline_start_ms", 0},
                      {"duration_ms", 1000},
                      {"style",
                       {{"x_percent", (i * 4 + 0.5) / 2.56 - 50},
                        {"width_percent", 100.0 / 256},
                        {"height_percent", 100}}}});
  }
  request.document =
      parse({{"settings", {{"width", 256}, {"height", 256}, {"fps", 30}}},
             {"tracks",
              {{{"kind", "video"}, {"id", "main"}, {"name", "Main"}},
               {{"kind", "overlay"}, {"id", "lines"}, {"name", "Lines"}, {"shapes", shapes}}}}});
  const QImage image(
      QString::fromStdString(save("lines", {.kind = Kind::picture, .short_side = 64}).string()));
  ASSERT_EQ(image.size(), QSize(64, 64));
  for (int x = 2; x < 62; ++x) EXPECT_NEAR(qRed(image.pixel(x, 32)), 64, 24) << x;
}

std::vector<float> mixed(const editor::ExportRequest& request, std::int64_t from,
                         std::int64_t count) {
  editor::Mixer mixer(editor::audio_plan(request.document, editor::facts_of(request.assets)),
                      request.files);
  std::vector<float> samples(static_cast<std::size_t>(count) * 2);
  mixer.render(from, samples.data(), count);
  return samples;
}

TEST_F(Format, CanBeOnlySound) {
  const fs::path path = save("sound", {.kind = Kind::sound,
                                       .range = std::pair{1000, 2000},
                                       .sound = ExportOptions::SoundFormat::wav});
  const std::string bytes = read_file(path);
  const std::size_t data = bytes.find("data") + 8;
  ASSERT_EQ(bytes.size() - data, 48'000U * 2 * 3);
  const std::vector<float> expected = mixed(request, 48'000, 48'000);
  double loudest = 0;
  double worst = 0;
  for (std::size_t i = 0; i < expected.size(); ++i) {
    const auto byte = [&](std::size_t k) {
      return static_cast<unsigned char>(bytes[data + 3 * i + k]);
    };
    const auto sample = static_cast<std::int32_t>(static_cast<std::uint32_t>(byte(0)) << 8 |
                                                  static_cast<std::uint32_t>(byte(1)) << 16 |
                                                  static_cast<std::uint32_t>(byte(2)) << 24);
    worst = std::max(worst, std::abs(sample / 2147483648.0 - expected[i]));
    loudest = std::max<double>(loudest, std::abs(expected[i]));
  }
  EXPECT_GT(loudest, 0.01);
  EXPECT_LT(worst, 2.0 / (1 << 23));

  const Written compressed(save("sound", {.kind = Kind::sound}));
  EXPECT_EQ(compressed.input->nb_streams, 1U);
  EXPECT_EQ(compressed.stream(AVMEDIA_TYPE_AUDIO)->codecpar->codec_id, AV_CODEC_ID_AAC);
  EXPECT_NEAR(static_cast<double>(compressed.input->duration) / AV_TIME_BASE, 3, 0.03);
}

TEST_F(Format, NeedsSoundForASound) {
  // The sound begins at 0.5 s.
  request.options = {.kind = Kind::sound, .range = std::pair{0, 500}};
  request.output = folder / "sound.m4a";
  try {
    editor::export_video(request, [](double) { return true; });
    FAIL();
  } catch (const std::runtime_error& error) {
    EXPECT_STREQ(error.what(), "There is no sound to export.");
  }
  EXPECT_TRUE(fs::is_empty(folder));
}

TEST_F(Format, CanBeAGif) {
  const fs::path path =
      save("film", {.kind = Kind::gif, .short_side = 90, .range = std::pair{1000, 2000}});
  const Written file(path);
  EXPECT_EQ(file.stream(AVMEDIA_TYPE_VIDEO)->codecpar->width, 160);
  const auto& packets = file.packets.at(AVMEDIA_TYPE_VIDEO);
  ASSERT_EQ(packets.size(), 15U);
  std::int64_t length = 0;
  for (const auto& packet : packets) {
    EXPECT_NEAR(static_cast<double>(packet.duration_ms), 67, 7);  // in hundredths of a second
    length += packet.duration_ms;
  }
  EXPECT_NEAR(static_cast<double>(length), 1000, 10);
  const std::string bytes = read_file(path);
  const std::size_t loop = bytes.find("NETSCAPE2.0");
  ASSERT_NE(loop, bytes.npos);
  EXPECT_EQ(bytes.substr(loop + 11, 5), std::string("\x03\x01\x00\x00\x00", 5));  // for ever
}

TEST_F(Format, CanBeAPicture) {
  const auto saved = [&](editor::Ms at) {
    const QImage image(
        QString::fromStdString(save("film", {.kind = Kind::picture, .range = std::pair{at, at}})));
    return image.convertToFormat(QImage::Format_RGBX8888);
  };
  const auto expect_same = [&](const QImage& image, editor::Ms at) {
    ASSERT_EQ(image.size(), QSize(320, 180));
    const QByteArray bytes(reinterpret_cast<const char*>(image.constBits()), image.sizeInBytes());
    EXPECT_EQ(difference(bytes, previewed(at, 320, 180)), 0) << at;
  };
  expect_same(saved(500), 500);
  expect_same(saved(3000), 3000);  // the end: the last frame
}

// --- captions ---

TEST_F(Format, HasCaptionsInside) {
  auto& items = *editor::items_of(*editor::find_track(request.document, "text"));
  items.push_back(items[0]);
  items[1].id = "t2";
  items[1].text = "Two\nlines";
  items[1].timeline_start_ms = 2000;
  const Written file(save("film", {.captions = Captions::in_file, .caption_track = "text"}));
  const AVStream* stream = file.stream(AVMEDIA_TYPE_SUBTITLE);
  ASSERT_NE(stream, nullptr);
  EXPECT_EQ(stream->codecpar->codec_id, AV_CODEC_ID_MOV_TEXT);
  EXPECT_GT(stream->codecpar->extradata_size, 0);
  EXPECT_EQ(file.captions(), (std::vector<std::string>{"500-1500 Hello", "2000-3000 Two\nlines"}));
  EXPECT_EQ(file.packets.at(AVMEDIA_TYPE_VIDEO).size(), 180U);

  // From 1 s on, and both at once from 1.25 s.
  items[1].timeline_start_ms = 1250;
  const Written part(save(
      "film",
      {.range = std::pair{1000, 3000}, .captions = Captions::in_file, .caption_track = "text"}));
  EXPECT_EQ(part.captions(), (std::vector<std::string>{"0-250 Hello", "250-500 Hello\nTwo\nlines",
                                                       "500-1250 Two\nlines"}));
}

TEST_F(Format, HasCaptionsBeside) {
  ExportOptions options{.captions = Captions::srt, .caption_track = "text"};
  const fs::path shown = save("film", options);
  EXPECT_EQ(read_file(folder / "film.srt"), "1\n00:00:00,500 --> 00:00:01,500\nHello\n");
  const QByteArray with_text = frame_of(shown, 60, 320, 180);

  options.captions = Captions::vtt;
  options.hide_caption_track = true;
  const QByteArray without = frame_of(save("film", options), 60, 320, 180);
  EXPECT_EQ(read_file(folder / "film.vtt"), "WEBVTT\n\n00:00:00.500 --> 00:00:01.500\nHello\n");
  EXPECT_GT(difference(with_text, without), 2);
  request.document.tracks.erase(request.document.tracks.begin() + 1);
  EXPECT_LT(difference(without, previewed(1000, 320, 180)), 5);
}

TEST_F(Format, LeavesOldCaptionsIfItIsStopped) {
  std::ofstream(folder / "film.srt") << "corrected by hand";
  request.options = {.captions = Captions::srt, .caption_track = "text"};
  request.output = folder / "film.mp4";
  int calls = 0;
  EXPECT_FALSE(editor::export_video(request, [&](double) { return ++calls < 5; }));
  EXPECT_EQ(read_file(folder / "film.srt"), "corrected by hand");
  EXPECT_EQ(std::distance(fs::directory_iterator(folder), {}), 1);
}

}  // namespace
