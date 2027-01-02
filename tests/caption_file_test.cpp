// SRT and WebVTT files, and which export options are refused (plan 26 §4.8).
#include "export/caption_file.hpp"

#include <gtest/gtest.h>

#include "export/export_options.hpp"
#include "support.hpp"

namespace {

using editor::Cue;
using editor::ExportOptions;
using editor::Size;
using nlohmann::json;
using Cues = std::vector<Cue>;

const Cues kTwo = {{1000, 2500, "Hello"}, {3'661'001, 3'662'000, "Two\nlines"}};

TEST(CaptionFile, IsWrittenAsSrt) {
  EXPECT_EQ(editor::to_srt(kTwo),
            "1\n00:00:01,000 --> 00:00:02,500\nHello\n\n"
            "2\n01:01:01,001 --> 01:01:02,000\nTwo\nlines\n");
}

TEST(CaptionFile, IsWrittenAsVtt) {
  EXPECT_EQ(editor::to_vtt(kTwo),
            "WEBVTT\n\n00:00:01.000 --> 00:00:02.500\nHello\n\n"
            "01:01:01.001 --> 01:01:02.000\nTwo\nlines\n");
  EXPECT_EQ(editor::to_vtt({{0, 1000, "a < b & c --> d"}}),
            "WEBVTT\n\n00:00:00.000 --> 00:00:01.000\na &lt; b &amp; c --&gt; d\n");
}

TEST(CaptionFile, ComesBackAsItWas) {
  const Cues cues = {
      {0, 40, "Größe 50 % – “x”"}, {40, 900, "R&D: 1 < 2\n你好"}, {500, 600, "&lt;"}};
  EXPECT_EQ(editor::read_captions(editor::to_srt(cues)), cues);
  EXPECT_EQ(editor::read_captions(editor::to_vtt(cues)), cues);
  // An empty line would end the cue.
  EXPECT_EQ(editor::read_captions(editor::to_srt({{0, 40, "a\n\nb"}})), (Cues{{0, 40, "a\nb"}}));
}

struct File {
  std::string name;
  std::string content;
  Cues cues;
};
void PrintTo(const File& file, std::ostream* out) { *out << file.name; }
class ForeignFile : public testing::TestWithParam<File> {};

TEST_P(ForeignFile, IsRead) {
  EXPECT_EQ(editor::read_captions(GetParam().content), GetParam().cues);
}

INSTANTIATE_TEST_SUITE_P(
    , ForeignFile,
    testing::Values(
        File{"Windows line ends and a byte order mark",
             "\xEF\xBB\xBF"
             "1\r\n00:00:01,000 --> 00:00:02,500\r\nHello\r\nyou\r\n\r\n2\r\n"
             "00:00:03,000 --> 00:00:04,000\r\nBye\r\n",
             {{1000, 2500, "Hello\nyou"}, {3000, 4000, "Bye"}}},
        File{"tags",
             "1\n00:00:01,000 --> 00:00:02,000\n{\\an8}<i>Hello</i> <font "
             "color=\"#ff0000\">you</font>"
             "\n",
             {{1000, 2000, "Hello you"}}},
        File{"short times, notes, styles, settings",
             "WEBVTT - My film\nKind: captions\n\nSTYLE\n::cue { color: red }\n\n"
             "NOTE nobody\nsees this\n\nintro\n00:01.500 --> 00:02.000 align:start line:0%\n"
             "<v Bob>Tom &amp; <c.loud>Jerry</c> &amp;lt;\n\n01:00.5 --> 01:01\nlater\n",
             {{1500, 2000, "Tom & Jerry &lt;"}, {60'500, 61'000, "later"}}},
        File{"no numbers, and points in SRT",
             "00:00:01.000 --> 00:00:02.000\none\n\n00:00:02.000 --> 00:00:03.000\ntwo",
             {{1000, 2000, "one"}, {2000, 3000, "two"}}},
        File{"no empty lines between cues",
             "1\n00:00:01,000 --> 00:00:02,000\none\n2\n00:00:02,000 --> 00:00:03,000\ntwo\n",
             {{1000, 2000, "one"}, {2000, 3000, "two"}}},
        File{"without text or time",
             "1\n00:00:01,000 --> 00:00:02,000\n\n2\n00:00:03,000 --> 00:00:03,000\nx\n\n"
             "3\n00:00:04,000 --> 00:00:05,000\n<i></i>\n\n4\n00:00:06,000 --> 00:00:07,000\ny\n",
             {{6000, 7000, "y"}}},
        File{"Windows-1252",
             "1\n00:00:01,000 --> 00:00:02,000\nCaf\xE9 \x96 \x93"
             "5 \x80\x94\n",
             {{1000, 2000, "Café – “5 €”"}}}),
    test_name<File>);

TEST(CaptionFile, MustBeOne) {
  for (const std::string& content :
       {std::string(), std::string("Hello"), std::string("a --> b"),
        read_file(std::filesystem::path(FIXTURES_DIR) / "media" / "turned.jpg")}) {
    try {
      editor::read_captions(content);
      ADD_FAILURE() << content.substr(0, 20);
    } catch (const std::runtime_error& error) {
      EXPECT_STREQ(error.what(), "This is not a caption file.");
    }
  }
}

TEST(Cues, AreThoseOfATrackInTheRange) {
  const auto document = parse(json::parse(R"({
    "settings": {"width": 1920, "height": 1080, "fps": 30}, "tracks": [
    {"kind": "video", "id": "main", "name": "Main"},
    {"kind": "overlay", "id": "t", "name": "t", "items": [
      {"id": "a", "text": "Hello", "timeline_start_ms": 1000, "duration_ms": 1500},
      {"id": "b", "text": "Bye", "timeline_start_ms": 4000, "duration_ms": 1000}]}]})"));
  const editor::Track& track = document.tracks.at(1);
  EXPECT_EQ(editor::cues_of(track, 0, 9000), (Cues{{1000, 2500, "Hello"}, {4000, 5000, "Bye"}}));
  EXPECT_EQ(editor::cues_of(track, 2000, 4500), (Cues{{0, 500, "Hello"}, {2000, 2500, "Bye"}}));
  EXPECT_EQ(editor::cues_of(track, 2500, 4000), Cues{});
}

TEST(Cues, AreCutWhereTheyOverlap) {
  EXPECT_EQ(editor::without_overlaps({{1000, 3000, "a"}, {2000, 4000, "b"}}),
            (Cues{{1000, 2000, "a"}, {2000, 3000, "a\nb"}, {3000, 4000, "b"}}));
  EXPECT_EQ(editor::without_overlaps({{5000, 6000, "a"}, {5000, 7000, "b"}, {8000, 9000, "c"}}),
            (Cues{{5000, 6000, "a\nb"}, {6000, 7000, "b"}, {8000, 9000, "c"}}));
  EXPECT_EQ(editor::without_overlaps(kTwo), kTwo);
}

// --- options ---

/// 90 s at 30 fps, with a text from 1 to 2 s.
editor::ProjectDocument project(int width, int height) {
  json document = json::parse(R"({"tracks": [
    {"kind": "video", "id": "main", "name": "Main", "clips": [
      {"id": "c", "asset_id": "a", "timeline_start_ms": 0, "source_in_ms": 0,
       "source_out_ms": 90000}]},
    {"kind": "overlay", "id": "empty", "name": "Empty"},
    {"kind": "overlay", "id": "text", "name": "Text", "items": [
      {"id": "t", "text": "x", "timeline_start_ms": 1000, "duration_ms": 1000}]}]})");
  document["settings"] = {{"width", width}, {"height", height}, {"fps", 30}};
  return parse(document);
}

TEST(OutputSize, KeepsTheShape) {
  const auto size = [](int width, int height, int side) {
    return editor::output_size(project(width, height).settings, side);
  };
  EXPECT_EQ(size(1920, 1080, 720), (Size{1280, 720}));
  EXPECT_EQ(size(1080, 1920, 720), (Size{720, 1280}));
  EXPECT_EQ(size(1000, 562, 480), (Size{854, 480}));
  EXPECT_EQ(size(1920, 1080, 0), (Size{1920, 1080}));
  EXPECT_EQ(size(1920, 1080, 2160), (Size{3840, 2160}));
}

struct Choice {
  std::string name;
  ExportOptions options;
  std::string refusal;  // part of it; empty if it is allowed
  int width = 1920;
  int height = 1080;
};
void PrintTo(const Choice& choice, std::ostream* out) { *out << choice.name; }
class CheckedOptions : public testing::TestWithParam<Choice> {};

TEST_P(CheckedOptions, AreAllowedOrRefused) {
  std::string refusal;
  try {
    editor::check_options(GetParam().options, project(GetParam().width, GetParam().height));
  } catch (const std::runtime_error& error) {
    refusal = error.what();
  }
  if (GetParam().refusal.empty()) {
    EXPECT_EQ(refusal, "");
  } else {
    EXPECT_NE(refusal.find(GetParam().refusal), refusal.npos) << refusal;
  }
}

using Kind = ExportOptions::Kind;
using Codec = ExportOptions::Codec;
using Captions = ExportOptions::Captions;
using Range = std::optional<std::pair<editor::Ms, editor::Ms>>;

INSTANTIATE_TEST_SUITE_P(
    , CheckedOptions,
    testing::Values(
        Choice{"defaults", {}, ""},
        Choice{"GIF of a minute", {.kind = Kind::gif, .range = Range({1000, 61'000})}, ""},
        Choice{
            "GIF a frame longer", {.kind = Kind::gif, .range = Range({1000, 61'034})}, "a minute"},
        Choice{"GIF of everything", {.kind = Kind::gif}, "a minute"},
        Choice{"captions in an MP4", {.captions = Captions::in_file, .caption_track = "text"}, ""},
        Choice{"captions in ProRes",
               {.codec = Codec::prores, .captions = Captions::in_file, .caption_track = "text"},
               "Only MP4"},
        Choice{"captions inside a sound",
               {.kind = Kind::sound, .captions = Captions::in_file, .caption_track = "text"},
               "Only MP4"},
        Choice{"captions beside ProRes",
               {.codec = Codec::prores, .captions = Captions::srt, .caption_track = "text"},
               ""},
        Choice{"captions beside a sound",
               {.kind = Kind::sound, .captions = Captions::vtt, .caption_track = "text"},
               ""},
        Choice{"captions beside a GIF",
               {.kind = Kind::gif,
                .range = Range({0, 5000}),
                .captions = Captions::srt,
                .caption_track = "text"},
               "only with a video"},
        Choice{"a track without texts",
               {.captions = Captions::srt, .caption_track = "empty"},
               "no captions"},
        Choice{"no texts in the range",
               {.range = Range({2000, 3000}), .captions = Captions::srt, .caption_track = "text"},
               "no captions"},
        Choice{"no track", {.captions = Captions::srt}, "no captions"},
        Choice{
            "a video track", {.captions = Captions::srt, .caption_track = "main"}, "no captions"},
        Choice{"large H.264", {.short_side = 2160}, "4096", 3840, 1600},
        Choice{"large HEVC", {.codec = Codec::hevc, .short_side = 2160}, "", 3840, 1600},
        Choice{"huge", {.codec = Codec::hevc, .short_side = 2160}, "too large", 3840, 480},
        Choice{"behind the end", {.range = Range({90'000, 95'000})}, "after the end"},
        Choice{"over the end", {.range = Range({89'000, 95'000})}, ""},
        Choice{"shorter than a frame", {.range = Range({1000, 1010})}, "shorter than one frame"},
        Choice{"backwards", {.range = Range({2000, 1000})}, "shorter than one frame"},
        Choice{
            "picture at the end", {.kind = Kind::picture, .range = Range({90'000, 90'000})}, ""}),
    test_name<Choice>);

TEST(Options, GiveTheirFrames) {
  const auto document = project(1920, 1080);
  const auto frames = [&](const ExportOptions& options) {
    const editor::FrameRange range = editor::frames_of(options, document);
    return std::pair(range.first, range.end);
  };
  EXPECT_EQ(frames({}), std::pair(std::int64_t{0}, std::int64_t{2700}));
  EXPECT_EQ(frames({.range = Range({1000, 2000})}), std::pair(std::int64_t{30}, std::int64_t{60}));
  EXPECT_EQ(frames({.range = Range({89'000, 95'000})}),
            std::pair(std::int64_t{2670}, std::int64_t{2700}));
  EXPECT_EQ(frames({.kind = Kind::picture, .range = Range({90'000, 90'000})}),
            std::pair(std::int64_t{2699}, std::int64_t{2700}));
}

TEST(Options, GiveTheEnding) {
  EXPECT_EQ(editor::extension_of({}), "mp4");
  EXPECT_EQ(editor::extension_of({.codec = Codec::hevc}), "mp4");
  EXPECT_EQ(editor::extension_of({.codec = Codec::prores}), "mov");
  EXPECT_EQ(editor::extension_of({.kind = Kind::sound}), "m4a");
  EXPECT_EQ(editor::extension_of({.kind = Kind::sound, .sound = ExportOptions::SoundFormat::wav}),
            "wav");
  EXPECT_EQ(editor::extension_of({.kind = Kind::picture}), "png");
  EXPECT_EQ(editor::extension_of({.kind = Kind::gif}), "gif");
}

TEST(ExportOptions, NeedOnlyTheMadeFilesInTheOutput) {
  using Kind = ExportOptions::Kind;
  using editor::MadeKind;
  const auto document = parse(json::parse(R"({"settings": {"fps": 30}, "tracks": [
    {"kind": "video", "id": "v", "name": "V", "clips": [
      {"id": "c1", "asset_id": "a", "timeline_start_ms": 20000, "source_in_ms": 0,
       "source_out_ms": 10000}]}]})"));
  const auto needs = [&](const ExportOptions& options, MadeKind kind) {
    return editor::uses_made(options, document, "c1", kind);
  };
  EXPECT_TRUE(needs({}, MadeKind::picture));
  EXPECT_TRUE(needs({}, MadeKind::sound));
  EXPECT_FALSE(needs({.kind = Kind::sound}, MadeKind::picture));
  EXPECT_TRUE(needs({.kind = Kind::sound}, MadeKind::sound));
  EXPECT_FALSE(needs({.kind = Kind::gif}, MadeKind::sound));
  const auto picture_at = [](editor::Ms at) {
    return ExportOptions{.kind = Kind::picture, .range = std::pair{at, at + 1}};
  };
  EXPECT_TRUE(needs(picture_at(25'000), MadeKind::picture));
  EXPECT_FALSE(needs(picture_at(25'000), MadeKind::sound));
  EXPECT_FALSE(needs(picture_at(5'000), MadeKind::picture));
  EXPECT_FALSE(needs({.range = std::pair{0, 10'000}}, MadeKind::picture));
  EXPECT_TRUE(needs({.range = std::pair{0, 21'000}}, MadeKind::picture));
}

}  // namespace
