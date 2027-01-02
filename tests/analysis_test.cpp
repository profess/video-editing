// The media layer and the analyzers. Expected values in fixtures/media/expected.json come from
// the web app's analyzers on the same files.
#include <CoreVideo/CoreVideo.h>
#include <gtest/gtest.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <functional>
#include <mutex>
#include <nlohmann/json.hpp>
#include <set>
#include <string>
#include <vector>

#include "analysis/analyze.hpp"
#include "analysis/beats.hpp"
#include "analysis/captions.hpp"
#include "analysis/loudness.hpp"
#include "analysis/motion.hpp"
#include "analysis/shots.hpp"
#include "analysis/silences.hpp"
#include "analysis/sound_parts.hpp"
#include "analysis/transcript.hpp"
#include "media/frames.hpp"
#include "media/still.hpp"
#include "support.hpp"

extern "C" {
#include <libavutil/frame.h>
}

namespace {

using nlohmann::json;
namespace fs = std::filesystem;

const fs::path kMedia = fs::path(FIXTURES_DIR) / "media";

/// Answers every question the same way, from any thread.
struct FakeVision : editor::LlmClient {
  std::function<editor::LlmResponse(int)> reply;
  std::atomic<int> calls = 0;
  std::atomic<std::size_t> images = 0;

  editor::LlmResponse complete(const std::vector<editor::Message>& messages,
                               const std::vector<rfl::Generic>& tools, editor::Deadline,
                               const editor::OnWriting&) override {
    EXPECT_TRUE(tools.empty());
    const json message = to_json(messages.at(0));
    for (const json& part : message.at("content")) {
      images += part.at("type") == "image_url";
    }
    return reply(calls++);
  }
};

using Spans = std::vector<std::pair<editor::Ms, editor::Ms>>;

template <class Items>
Spans spans(const Items& items) {
  Spans all;
  for (const auto& item : items) all.emplace_back(item.start_ms, item.end_ms);
  return all;
}

Spans spans(const json& items) {
  Spans all;
  for (const json& item : items) all.emplace_back(item.at("start_ms"), item.at("end_ms"));
  return all;
}

// --- against the web app ---

class Media : public testing::TestWithParam<const char*> {};

TEST_P(Media, IsAnalyzedLikeInTheWebApp) {
  const fs::path file = kMedia / GetParam();
  const json expected = read_json(kMedia / "expected.json").at(GetParam());
  const editor::MediaFacts facts = editor::probe(file);
  EXPECT_EQ(to_json(rfl::to_generic(facts)), expected.at("facts"));
  if (facts.has_audio) {
    EXPECT_EQ(spans(editor::detect_silences(file, facts.duration_ms).items),
              spans(expected.at("silences").at("items")));
  }
  if (facts.has_video) {
    EXPECT_EQ(spans(editor::detect_shots(file, facts.duration_ms).items),
              spans(expected.at("shots").at("items")));
  }
}

INSTANTIATE_TEST_SUITE_P(, Media, testing::Values("footage.mkv", "rotated.mp4", "sound.m4a"),
                         [](const auto& info) { return fs::path(info.param).stem().string(); });

TEST(Probe, UnreadableFilesAreErrorsWithoutTheirPath) {
  for (const fs::path& file : {kMedia / "expected.json", kMedia / "missing.mp4"}) {
    try {
      editor::probe(file);
      FAIL() << "read " << file;
    } catch (const editor::MediaError& error) {
      EXPECT_EQ(std::string(error.what()).find(kMedia.string()), std::string::npos);
    }
  }
}

// --- stills ---

// Their files are small: `half_red.png` is 4 x 2, white, with a red pixel of opacity 128 at the top
// left; `opaque.png` is 4 x 2, white, with a channel for opacity; `turned.jpg` is 40 x 20, blue,
// with EXIF orientation 6; `photo.heic` is the same without one, made by `sips`.
TEST(Probe, KnowsPictures) {
  struct Row {
    const char* name;
    int width, height, transparent_permille;
  };
  for (const Row& row : {Row{"half_red.png", 4, 2, 125},
                         {"opaque.png", 4, 2, 0},
                         {"turned.jpg", 20, 40, 0},
                         {"photo.heic", 40, 20, 0}}) {
    const editor::MediaFacts facts = editor::probe(kMedia / row.name);
    EXPECT_TRUE(facts.is_still && facts.has_video && !facts.has_audio) << row.name;
    EXPECT_EQ(facts.width, row.width) << row.name;
    EXPECT_EQ(facts.height, row.height) << row.name;
    EXPECT_EQ(facts.transparent_permille, row.transparent_permille) << row.name;
    EXPECT_EQ(facts.duration_ms, 5000) << row.name;
    EXPECT_EQ(facts.fps_num, 1) << row.name;
    EXPECT_EQ(facts.fps_den, 1) << row.name;
  }
  try {
    editor::probe(kMedia / "not_a_picture.png");
    FAIL() << "read a text";
  } catch (const editor::MediaError& error) {
    EXPECT_EQ(std::string(error.what()).find(kMedia.string()), std::string::npos);
  }
}

TEST(Stills, AreReadWithColoursMultipliedByOpacity) {
  const auto pixels = editor::read_still(kMedia / "half_red.png", 4096);
  ASSERT_EQ(CVPixelBufferGetPixelFormatType(pixels.get()), kCVPixelFormatType_32BGRA);
  ASSERT_EQ(CVPixelBufferGetWidth(pixels.get()), 4U);
  CVPixelBufferLockBaseAddress(pixels.get(), kCVPixelBufferLock_ReadOnly);
  const auto* bytes = static_cast<const unsigned char*>(CVPixelBufferGetBaseAddress(pixels.get()));
  const std::vector<int> expected = {0, 0, 128, 128, 255, 255, 255, 255};
  for (std::size_t i = 0; i < expected.size(); ++i) EXPECT_NEAR(bytes[i], expected[i], 2) << i;
  CVPixelBufferUnlockBaseAddress(pixels.get(), kCVPixelBufferLock_ReadOnly);
}

// --- frames ---

/// The average red, green and blue of the left or right half (or top or bottom) of a JPEG.
std::vector<int> average_color(const std::string& jpeg, const std::string& crop) {
  // Tests run at the same time, so each process has its own file.
  const fs::path file =
      fs::path(testing::TempDir()) / ("frame-" + std::to_string(getpid()) + ".jpg");
  std::ofstream(file, std::ios::binary) << jpeg;
  std::vector<int> color;
  editor::run_filters(file, editor::MediaKind::video,
                      "crop=" + crop + ",scale=1:1:flags=area,format=rgb24",
                      [&](const AVFrame& frame, std::int64_t) {
                        color.assign(frame.data[0], frame.data[0] + 3);
                        return true;
                      });
  fs::remove(file);
  return color;
}

TEST(Frames, ComeFromTheRightTime) {
  // Red until 2 s, a test picture until 4 s, then blue; the file's own clock starts at 1.5 s.
  const auto red = average_color(editor::grab_frame(kMedia / "footage.mkv", 1900), "iw:ih");
  const auto blue = average_color(editor::grab_frame(kMedia / "footage.mkv", 4000), "iw:ih");
  EXPECT_GT(red.at(0), 200);
  EXPECT_LT(red.at(2), 50);
  EXPECT_LT(blue.at(0), 50);
  EXPECT_GT(blue.at(2), 200);
}

TEST(Frames, AreUpright) {
  // Stored with red on the left; shown turned, so red is at the bottom.
  const std::string jpeg = editor::grab_frame(kMedia / "rotated.mp4", 0);
  EXPECT_GT(average_color(jpeg, "iw:ih/2:0:ih/2").at(0), 200);
  EXPECT_GT(average_color(jpeg, "iw:ih/2:0:0").at(2), 200);
}

TEST(Frames, OfAPictureAreItsPictureAtAnyTime) {
  for (const editor::Ms at : {-5000, 0, 90'000}) {
    const auto blue = average_color(editor::grab_frame(kMedia / "turned.jpg", at), "iw:ih:0:0");
    EXPECT_NEAR(blue.at(0), 0, 6);
    EXPECT_NEAR(blue.at(1), 0, 6);
    EXPECT_NEAR(blue.at(2), 255, 6);
  }
  // 384 wide and 192 high: the middle of the first pixel is at 48, 48. Half red on grey.
  const auto corner = average_color(editor::grab_frame(kMedia / "half_red.png", 0), "4:4:46:46");
  EXPECT_NEAR(corner.at(0), 192, 12);
  EXPECT_NEAR(corner.at(1), 64, 12);
}

TEST(Frames, AreUnavailablePastTheEndAndForUnknownAssets) {
  EXPECT_THROW(editor::grab_frame(kMedia / "footage.mkv", 60'000), editor::FrameUnavailable);
  EXPECT_THROW(editor::grab_frame(kMedia / "sound.m4a", 0), editor::FrameUnavailable);
  editor::AssetFrames frames({{"a", kMedia / "footage.mkv"}});
  EXPECT_TRUE(frames.frame("a", 0).starts_with("\xFF\xD8"));
  EXPECT_THROW(frames.frame("b", 0), editor::FrameUnavailable);
}

// --- shots ---

TEST(Shots, CoverTheAssetInPartsOfOneToTenSeconds) {
  const auto build = [](std::vector<editor::Ms> cuts, editor::Ms duration) {
    return spans(editor::build_shots(std::move(cuts), duration).items);
  };
  EXPECT_EQ(build({}, 4000), (Spans{{0, 4000}}));
  EXPECT_EQ(build({4000, 2000}, 6000), (Spans{{0, 2000}, {2000, 4000}, {4000, 6000}}));
  EXPECT_EQ(build({2000, 2500}, 6000), (Spans{{0, 2500}, {2500, 6000}}));  // joins the previous
  EXPECT_EQ(build({500}, 6000), (Spans{{0, 6000}}));                       // joins the next
  EXPECT_EQ(build({}, 25'000), (Spans{{0, 8333}, {8333, 16667}, {16667, 25'000}}));
  EXPECT_EQ(build({7000, 30'000}, 10'000), (Spans{{0, 7000}, {7000, 10'000}}));
  EXPECT_EQ(build({}, 400), (Spans{{0, 400}}));
}

TEST(Shots, AreLookedForOnlyWhereKeyframesDiffer) {
  using Stretches = std::vector<editor::Stretch>;
  const auto choose = editor::choose_stretches;
  EXPECT_EQ(choose({}, 9000), (Stretches{{0, 0, 9000}}));
  EXPECT_EQ(choose({{0, 0}}, 9000), (Stretches{{0, 0, 9000}}));
  // The same scene all along: only what comes after the last keyframe.
  EXPECT_EQ(choose({{0, 0}, {1000, 7.9}, {3500, 2}}, 4000), (Stretches{{1000, 3500, 4000}}));
  // One that differs, with the keyframe before it to get going.
  EXPECT_EQ(choose({{0, 0}, {1000, 0}, {2000, 0}, {3000, 8}, {4000, 0}}, 4000),
            (Stretches{{1000, 2000, 3000}}));
  // Far apart, and neighbours are joined.
  EXPECT_EQ(choose({{0, 0}, {1000, 0}, {3501, 0}, {4000, 50}, {5000, 0}}, 5000),
            (Stretches{{0, 1000, 4000}}));
  // The file doesn't begin with a keyframe.
  EXPECT_EQ(choose({{500, 0}, {1000, 0}}, 1000), (Stretches{{0, 0, 500}}));
}

/// Cuts at 4, 7.5 and 11 s, and in between a pattern that moves fast. A keyframe every second.
TEST(Shots, AreTheSameAsWhenEveryPictureIsRead) {
  const auto facts = editor::probe(kMedia / "cuts.mkv");
  std::vector<double> steps;
  const auto shots = editor::detect_shots(kMedia / "cuts.mkv", facts.duration_ms,
                                          [&](double share) { steps.push_back(share); });
  std::vector<editor::Ms> starts;
  for (const editor::Shot& shot : shots.items) starts.push_back(shot.start_ms);
  EXPECT_EQ(starts, (std::vector<editor::Ms>{0, 4000, 7500, 11'000}));
  EXPECT_TRUE(std::ranges::is_sorted(steps));
  EXPECT_GT(steps.back(), 0.99);
}

// --- sound in parts ---

/// Quiet noise, with silence in the given ranges (ms).
std::vector<float> noise(editor::Ms length, const Spans& silences) {
  std::vector<float> samples(static_cast<std::size_t>(length * editor::kSamplesPerMs));
  for (std::size_t i = 0; i < samples.size(); ++i) samples[i] = i % 2 == 0 ? 0.25F : -0.25F;
  for (const auto& [from, to] : silences) {
    std::fill(samples.begin() + from * editor::kSamplesPerMs,
              samples.begin() + to * editor::kSamplesPerMs, 0.0F);
  }
  return samples;
}

TEST(SoundParts, AreCutWhereItIsQuiet) {
  const auto cut = [](const Spans& silences) {
    return editor::quietest_point(noise(80'000, silences), 0, 60'000);
  };
  EXPECT_EQ(cut({}), 60'000);                  // equally loud everywhere: at the mark
  EXPECT_EQ(cut({{50'000, 50'300}}), 50'160);  // the first middle inside, from the mark
  EXPECT_EQ(cut({{40'000, 42'000}}), 60'000);  // too far away
  EXPECT_EQ(cut({{52'000, 53'000}, {66'000, 67'000}}), 66'160);  // the nearer one
  const auto samples = noise(80'000, {{59'000, 59'400}});
  EXPECT_EQ(editor::quietest_point(samples, 100'000, 160'000), 159'240);  // times in the file
}

using Parts = std::vector<editor::SoundPart>;

Parts read_parts(const fs::path& file, editor::Ms from, editor::Ms duration) {
  Parts parts;
  editor::read_sound_parts(file, from, duration,
                           [&](editor::SoundPart part) { parts.push_back(std::move(part)); });
  return parts;
}

/// When each beep begins, in ms of the file.
std::vector<double> beeps(const Parts& parts) {
  std::vector<double> starts;
  double last = -1000;
  for (const editor::SoundPart& part : parts) {
    for (std::size_t i = 0; i < part.samples.size(); ++i) {
      if (std::abs(part.samples[i]) < 0.1F) continue;
      const double at =
          static_cast<double>(part.start_ms) + static_cast<double>(i) / editor::kSamplesPerMs;
      if (at - last > 100) starts.push_back(at);
      last = at;
    }
  }
  return starts;
}

/// A beep each second for 20 s, without any sound from about 4.3 to 7.6 s.
class SoundPartsOf : public testing::TestWithParam<const char*> {};

TEST_P(SoundPartsOf, HaveTheirTimeInTheFile) {
  const fs::path file = kMedia / GetParam();
  // From the start, in the middle, inside the hole.
  for (const editor::Ms from : {0, 2'500, 6'500, 10'500}) {
    const auto heard = beeps(read_parts(file, from, 20'000));
    std::vector<double> expected;
    for (int second = 0; second < 20; ++second) {
      if (second * 1000 >= from && (second <= 4 || second >= 8)) expected.push_back(second * 1000);
    }
    ASSERT_EQ(heard.size(), expected.size()) << from;
    for (std::size_t i = 0; i < heard.size(); ++i) EXPECT_NEAR(heard[i], expected[i], 1) << from;
  }
}

INSTANTIATE_TEST_SUITE_P(, SoundPartsOf, testing::Values("beeps_44.mkv", "beeps_48.mkv"),
                         [](const auto& info) { return fs::path(info.param).stem().string(); });

/// A sound file with one 16-bit channel.
fs::path write_wav(const std::vector<float>& samples) {
  const fs::path file =
      fs::path(testing::TempDir()) / ("sound-" + std::to_string(getpid()) + ".wav");
  std::ofstream out(file, std::ios::binary);
  const auto number = [&](std::uint32_t value, int bytes) {
    for (int i = 0; i < bytes; ++i) out.put(static_cast<char>(value >> (8 * i)));
  };
  const auto size = static_cast<std::uint32_t>(samples.size() * 2);
  out << "RIFF";
  number(36 + size, 4);
  out << "WAVEfmt ";
  number(16, 4);
  number(1, 2);
  number(1, 2);
  number(editor::kSoundRate, 4);
  number(editor::kSoundRate * 2, 4);
  number(2, 2);
  number(16, 2);
  out << "data";
  number(size, 4);
  for (const float sample : samples) {
    number(static_cast<std::uint16_t>(static_cast<std::int16_t>(sample * 32767)), 2);
  }
  return file;
}

TEST(SoundParts, AreAboutAMinuteLong) {
  const auto starts = [](editor::Ms length, editor::Ms from = 0) {
    const fs::path file = write_wav(noise(length, {}));
    std::vector<editor::Ms> all;
    editor::Ms end = from;
    for (const auto& part : read_parts(file, from, length)) {
      EXPECT_EQ(part.start_ms, end);  // nothing is lost or read twice
      all.push_back(part.start_ms);
      end += static_cast<editor::Ms>(part.samples.size()) / editor::kSamplesPerMs;
    }
    EXPECT_EQ(end, length);
    fs::remove(file);
    return all;
  };
  using Starts = std::vector<editor::Ms>;
  EXPECT_EQ(starts(20'000), Starts{0});
  EXPECT_EQ(starts(89'980), Starts{0});  // less than 30 s would be left
  EXPECT_EQ(starts(90'000), (Starts{0, 60'000}));
  EXPECT_EQ(starts(200'000), (Starts{0, 60'000, 120'000}));
  EXPECT_EQ(starts(200'000, 45'000), (Starts{45'000, 105'000, 165'000}));
}

TEST(SoundParts, CanBeStopped) {
  const editor::StopFlag stop = true;
  EXPECT_THROW(editor::read_sound_parts(
                   kMedia / "beeps_48.mkv", 0, 20'000, [](const auto&) { FAIL(); }, &stop),
               editor::Stopped);
}

// --- transcript ---

std::string describe(const std::vector<editor::Word>& words) {
  std::string out;
  for (const auto& word : words) {
    out += "[" + word.text + " " + std::to_string(word.start_ms) + "-" +
           std::to_string(word.end_ms) + "]";
  }
  return out;
}

TEST(Transcript, TokensBecomeWordsWithoutThePauseAfterThem) {
  EXPECT_EQ(describe(editor::words_from_tokens({{" Um", 500},
                                                {",", 900},
                                                {" pa", 1100},
                                                {"uses", 1300},
                                                {".", 2000},
                                                {" \"", 2100},
                                                {"Hi", 2300},
                                                {"\"", 2600}},
                                               100, true)),
            "[ Um, 100-500][ pauses. 900-1300][ \"Hi\" 2000-2300]");
}

TEST(Transcript, LanguagesWithoutSpacesGetOneWordPerCharacter) {
  EXPECT_EQ(describe(editor::words_from_tokens(
                {{"你", 100}, {"\xE5\xA5", 200}, {"\xBD", 300}, {"。", 400}}, 0, false)),
            "[你 0-100][好。 100-300]");
}

TEST(Transcript, WordsAfterAPauseStartNoEarlierThanPlausible) {
  std::vector<editor::Sentence> sentences(2);
  sentences[0].words = {{0, 200, " a"}, {200, 400, " b"}, {400, 900, " c,"}, {900, 3000, " d"}};
  sentences[1].words = {{3000, 5000, " Um"}, {5000, 5200, " e"}, {5200, 5400, " f"}};
  editor::shorten_after_pauses(sentences);
  EXPECT_EQ(describe(sentences[0].words), "[ a 0-200][ b 200-400][ c, 400-900][ d 2600-3000]");
  EXPECT_EQ(describe(sentences[1].words), "[ Um 4600-5000][ e 5000-5200][ f 5200-5400]");
}

/// The words "before" (0 to 400) and the given one, corrected with the silences.
std::string corrected(editor::Word word, std::vector<editor::Silence> silences) {
  editor::TranscriptData data{"en", {{0, 0, "", {{0, 400, " before"}, word}}}};
  editor::correct_word_starts(data, {std::move(silences)});
  EXPECT_EQ(data.sentences[0].end_ms, data.sentences[0].words.back().end_ms);
  return describe(data.sentences[0].words);
}

TEST(Transcript, WordsStartWhereTheSilenceBeforeThemEnds) {
  const std::string first = "[ before 0-400]";
  EXPECT_EQ(corrected({400, 1500, " so"}, {{420, 1200}}), first + "[ so 1200-1500]");
  EXPECT_EQ(corrected({400, 2500, " so"}, {{420, 1200}, {1300, 2300}}), first + "[ so 2300-2500]");
  EXPECT_EQ(corrected({400, 1500, " so"}, {}), first + "[ so 400-1500]");
  EXPECT_EQ(corrected({1300, 1500, " so"}, {{420, 1200}}), first + "[ so 1300-1500]");
  // Ends 50 ms after the word: it was just placed too early. 200 ms after: not its silence.
  EXPECT_EQ(corrected({400, 1500, " so"}, {{420, 1550}}), first + "[ so 1550-1610]");
  EXPECT_EQ(corrected({400, 1500, " so"}, {{420, 1700}}), first + "[ so 400-1500]");
}

TEST(Transcript, CorrectsTheFirstWordOfASentenceAndMovesTheNext) {
  editor::TranscriptData data{
      "en",
      {{0, 0, "", {{0, 400, " One."}}}, {0, 0, "", {{400, 1480, " Okay"}, {1500, 1700, " so"}}}}};
  editor::correct_word_starts(data, {{{420, 1500}}});
  EXPECT_EQ(describe(data.sentences[1].words), "[ Okay 1500-1560][ so 1560-1700]");
  EXPECT_EQ(data.sentences[1].start_ms, 1500);
}

TEST(Transcript, QuietSpeechInsideASilenceStays) {
  editor::TranscriptData data{
      "en", {{0, 0, "", {{1000, 1300, " a"}, {1300, 1600, " b"}, {1600, 1900, " c"}}}}};
  editor::correct_word_starts(data, {{{500, 5000}}});
  EXPECT_EQ(describe(data.sentences[0].words), "[ a 1000-1300][ b 1300-1600][ c 1600-1900]");
}

// --- captions ---

TEST(Captions, AreCleanedUp) {
  EXPECT_EQ(editor::clean_caption("  \"A dog runs\n across a park.\"  "),
            "A dog runs across a park.");
  EXPECT_EQ(editor::clean_caption("  \n "), std::nullopt);
  EXPECT_EQ(editor::clean_caption("\"\""), std::nullopt);
  EXPECT_EQ(editor::clean_caption(std::string(400, 'x')), std::string(300, 'x'));
}

using Captions = std::vector<std::optional<std::string>>;

TEST(CaptionShots, OneFailedShotDoesNotStopTheOthers) {
  FakeVision vision;
  vision.reply = [](int call) -> editor::LlmResponse {
    if (call == 0) throw editor::LlmError("busy");
    return {"A shot.", {}};
  };
  const editor::ShotsData shots = editor::build_shots({2000, 4000}, 6000);
  const auto data = editor::caption_shots(kMedia / "footage.mkv", shots, {}, vision);
  ASSERT_EQ(data.captions.size(), 3u);
  EXPECT_EQ(std::ranges::count(data.captions, std::optional<std::string>("A shot.")), 2);
  EXPECT_EQ(vision.images, 12u);
}

/// Shots of 8 ms at the start of the file, so that each has pictures.
editor::ShotsData short_shots(std::size_t count) {
  editor::ShotsData shots;
  shots.items.assign(count, {0, 8, std::nullopt});
  return shots;
}

TEST(CaptionShots, AreMadeInAnOrderThatSpreads) {
  EXPECT_EQ(editor::spread_order(0), std::vector<std::size_t>{});
  EXPECT_EQ(editor::spread_order(1), std::vector<std::size_t>{0});
  EXPECT_EQ(editor::spread_order(7), (std::vector<std::size_t>{0, 4, 2, 6, 1, 5, 3}));
  EXPECT_EQ(editor::spread_order(8), (std::vector<std::size_t>{0, 4, 2, 6, 1, 5, 3, 7}));
  auto order = editor::spread_order(200);
  // The first tenth has no hole of more than an eighth.
  std::vector<std::size_t> first(order.begin(), order.begin() + 20);
  std::ranges::sort(first);
  for (std::size_t i = 1; i < first.size(); ++i) EXPECT_LE(first[i] - first[i - 1], 25U);
  std::ranges::sort(order);
  for (std::size_t i = 0; i < 200; ++i) EXPECT_EQ(order.at(i), i);
}

TEST(CaptionShots, GoOnWithWhatIsMissing) {
  FakeVision vision;
  vision.reply = [](int) { return editor::LlmResponse{"new", {}}; };
  editor::CaptionsData known{Captions(300)};  // more than the 200 of version 1
  known.captions[7] = "old";
  std::size_t reports = 0;
  const auto data =
      editor::caption_shots(kMedia / "rotated.mp4", short_shots(300), known, vision,
                            {.on_some = [&](const editor::CaptionsData&) { ++reports; }});
  EXPECT_EQ(vision.calls, 299);
  EXPECT_EQ(reports, 299U);
  EXPECT_EQ(data.captions[7], "old");
  EXPECT_EQ(std::ranges::count(data.captions, std::optional<std::string>("new")), 299);
}

/// "calls: error", or "calls: ready with n captions".
std::string caption_with(const std::function<editor::LlmResponse(int)>& reply, std::size_t shots,
                         std::size_t known = 0, const char* file = "rotated.mp4") {
  FakeVision vision;
  vision.reply = reply;
  editor::CaptionsData so_far{Captions(shots)};
  std::fill_n(so_far.captions.begin(), known, "known");
  std::string end;
  try {
    const auto data = editor::caption_shots(kMedia / file, short_shots(shots), so_far, vision);
    const auto count = std::ranges::count_if(data.captions, [](auto& c) { return c.has_value(); });
    end = "ready with " + std::to_string(count) + " captions";
  } catch (const std::runtime_error& error) {
    end = error.what();
  }
  return std::to_string(vision.calls) + ": " + end;
}

TEST(CaptionShots, GiveUpWhenTheModelIsGone) {
  const auto gone = [](int) -> editor::LlmResponse { throw editor::LlmError("gone"); };
  // Few are left, and none of the requests works.
  EXPECT_EQ(caption_with(gone, 100, 95), "5: the model stopped answering: gone");
  EXPECT_EQ(caption_with(gone, 3), "3: no shot could be captioned: gone");
  EXPECT_EQ(caption_with([](int) { return editor::LlmResponse{" ", {}}; }, 3),
            "3: no shot could be captioned: the model returned no captions");
  // A few more requests are under way at the eighth failure, and a slow answer begins the count
  // again.
  const auto after_ten = [&](int call) {
    return call < 10 ? editor::LlmResponse{"A shot.", {}} : gone(call);
  };
  const std::string end = caption_with(after_ten, 100);
  EXPECT_LE(std::stoi(end), 35) << end;
  EXPECT_TRUE(end.ends_with(": the model stopped answering: gone")) << end;
}

TEST(CaptionShots, SurviveFailuresNowAndThen) {
  const auto every_third = [](int call) -> editor::LlmResponse {
    if (call % 3 == 0) throw editor::LlmError("busy");
    return {"A shot.", {}};
  };
  EXPECT_EQ(caption_with(every_third, 60), "60: ready with 40 captions");
}

TEST(CaptionShots, MissingPicturesSayNothingAboutTheModel) {
  FakeVision vision;
  vision.reply = [](int) { return editor::LlmResponse{"A shot.", {}}; };
  editor::ShotsData shots = short_shots(40);
  for (std::size_t i = 1; i < shots.items.size(); ++i) shots.items[i] = {90'000, 90'008, {}};
  const auto data = editor::caption_shots(kMedia / "rotated.mp4", shots, {}, vision);
  EXPECT_EQ(vision.calls, 1);
  EXPECT_EQ(data.captions[0], "A shot.");
}

// --- loudness, motion and beats (plan 10 §4.2) ---

TEST(Beats, OfASongWithAFixedTempo) {
  // Clicks at 120 BPM from 0 on, louder from 10 s on.
  const editor::BeatsData found = editor::detect_beats(kMedia / "clicks.m4a", 20'000);
  EXPECT_EQ(found.bpm, 120);
  ASSERT_EQ(found.beats.size(), 40U);
  for (std::size_t i = 0; i < found.beats.size(); ++i) {
    EXPECT_NEAR(static_cast<double>(found.beats[i].at_ms), 500.0 * static_cast<double>(i), 20);
  }
  EXPECT_LT(found.beats[10].strength, found.beats[30].strength);
}

TEST(Beats, FollowTheBassAndNotALouderOffBeat) {
  // A bass drum every 50 frames, and between them something louder without bass.
  editor::Onsets onsets{std::vector<double>(3000), std::vector<double>(3000)};
  for (std::size_t t = 0; t < 3000; t += 50) {
    onsets.all[t] = 0.5;
    onsets.bass[t] = 1;
    onsets.all[t + 25] = 0.8;
  }
  const editor::BeatsData found = editor::track_beats(onsets);
  EXPECT_EQ(found.bpm, 120);
  ASSERT_GT(found.beats.size(), 55U);
  for (const editor::Beat& beat : found.beats) EXPECT_EQ(beat.at_ms % 500, 0) << beat.at_ms;
}

TEST(Beats, NeedSound) {
  EXPECT_TRUE(editor::track_beats({}).beats.empty());
  const editor::Onsets silence{std::vector<double>(3000), std::vector<double>(3000)};
  EXPECT_TRUE(editor::track_beats(silence).beats.empty());
  EXPECT_EQ(editor::track_beats(silence).bpm, 0);
  EXPECT_NO_THROW(editor::track_beats({{1}, {1}}));  // 10 ms
}

TEST(Loudness, ReachesTheEndOfAFileOfAnyLength) {
  // The same tone for 2.25 s. The summary of FFmpeg's tool says -9.7 LUFS.
  const editor::LoudnessData loudness = editor::measure_loudness(kMedia / "steady.m4a");
  ASSERT_EQ(loudness.windows.size(), 23U);
  EXPECT_NEAR(loudness.windows.back(), loudness.windows[10], 10);
  EXPECT_NEAR(loudness.windows[21], loudness.windows[10], 10);
  EXPECT_NEAR(loudness.whole_db10, -97, 3);
}

TEST(Loudness, SaysWhereItIsLoud) {
  // A tone from 5 to 6 s, 48 dB louder than the rest.
  const editor::LoudnessData loudness = editor::measure_loudness(kMedia / "tone.m4a");
  ASSERT_NEAR(static_cast<double>(loudness.windows.size()), 100, 1);
  const auto loud = [&](std::size_t window) { return loudness.windows.at(window) > -200; };
  for (std::size_t i = 0; i < 98; ++i) {
    if (i >= 50 && i < 60) EXPECT_TRUE(loud(i)) << i;
    if (i < 48 || i >= 62) EXPECT_FALSE(loud(i)) << i;
  }
}

TEST(Loudness, KeepsItsPlaceAfterAHoleInTheSound) {
  // A beep each second for 20 s, without any sound from about 4.3 to 7.6 s.
  const auto windows = editor::measure_loudness(kMedia / "beeps_48.mkv").windows;
  ASSERT_NEAR(static_cast<double>(windows.size()), 200, 1);
  for (const std::size_t second : {2, 9, 15, 18}) {
    EXPECT_GT(windows[second * 10], windows[second * 10 + 5] + 100) << second;
  }
  EXPECT_EQ(windows[60], -700);
}

TEST(Motion, IsWhereThePictureMovesAndNotAtCuts) {
  // Still until 4 s with a cut at 2 s, moving until 6 s, then still.
  const auto windows = editor::measure_motion(kMedia / "moving.mp4").windows;
  ASSERT_NEAR(static_cast<double>(windows.size()), 80, 1);
  for (std::size_t i = 0; i < 79; ++i) {
    if (i < 39 || i > 61) EXPECT_LT(windows[i], 20) << i;
    if (i > 41 && i < 59) EXPECT_GT(windows[i], 50) << i;
  }
  EXPECT_EQ(editor::without_cuts({0, 900, 0, 5, 9, 7}), (std::vector{0, 0, 5, 5, 7, 7}));
}

// --- the whole index ---

TEST(Analyze, ALayerThatFailsFailsAlone) {
  FakeVision vision;
  vision.reply = [](int) -> editor::LlmResponse { throw editor::LlmError("model is gone"); };
  editor::Transcriber no_model("/missing/model", "/missing/vad");
  const fs::path file = kMedia / "footage.mkv";
  const auto layers =
      editor::analyze(file, editor::probe(file), {.transcriber = &no_model, .vision = &vision});
  EXPECT_EQ(layers.silences.status, editor::LayerStatus::ready);
  EXPECT_EQ(layers.shots.status, editor::LayerStatus::ready);
  EXPECT_EQ(layers.transcript.status, editor::LayerStatus::failed);
  EXPECT_EQ(layers.transcript.error, "the speech recognition model is missing or damaged");
  EXPECT_EQ(layers.captions.status, editor::LayerStatus::failed);
  // Which shot fails first is a matter of timing, and the last one has no frame at 6.2 s.
  EXPECT_TRUE(layers.captions.error.value_or("").starts_with("no shot could be captioned: "));
}

TEST(Analyze, SkipsWhatTheFileLacksAndWaitsForMissingModels) {
  const auto status = [](const char* name) {
    const auto layers = editor::analyze(kMedia / name, editor::probe(kMedia / name), {});
    std::string all;
    const auto add = [&](const auto& layer) { all += rfl::enum_to_string(layer.status) + " "; };
    add(layers.silences);
    add(layers.transcript);
    add(layers.shots);
    add(layers.captions);
    add(layers.loudness.value());
    add(layers.motion.value());
    add(layers.beats.value());
    return all;
  };
  EXPECT_EQ(status("sound.m4a"), "ready pending skipped skipped ready skipped ready ");
  EXPECT_EQ(status("rotated.mp4"), "skipped skipped ready pending skipped ready skipped ");
  EXPECT_EQ(status("footage.mkv"), "ready pending ready pending ready ready skipped ");
  EXPECT_EQ(status("photo.heic"), "skipped skipped ready pending skipped skipped skipped ");
}

TEST(Analyze, DescribesAPictureOnceForEveryClipOfIt) {
  FakeVision vision;
  vision.reply = [](int) { return editor::LlmResponse{"A photo.", {}}; };
  const fs::path file = kMedia / "photo.heic";
  const auto layers = editor::analyze(file, editor::probe(file), {.vision = &vision});
  ASSERT_TRUE(layers.shots.ready() && layers.captions.ready());
  EXPECT_EQ(spans(layers.shots.ready()->items), (Spans{{-86'400'000'000, 86'400'000'000}}));
  EXPECT_EQ(layers.captions.ready()->captions,
            (std::vector{std::optional<std::string>("A photo.")}));
  EXPECT_EQ(vision.images, 1);
  EXPECT_FALSE(editor::has_work(layers, true, true));
}

TEST(Analyze, KeepsFinishedLayersWhenStoppedAndGoesOnFromThere) {
  const fs::path file = kMedia / "footage.mkv";
  const auto facts = editor::probe(file);
  editor::StopFlag stop = false;
  editor::FootageLayers saved;
  const auto stop_after_silences = [&](const editor::FootageLayers& so_far) {
    saved = so_far;
    stop = true;
  };
  EXPECT_THROW(editor::analyze(file, facts, {.stop = &stop, .on_change = stop_after_silences}),
               editor::Stopped);
  ASSERT_TRUE(saved.silences.ready());
  EXPECT_TRUE(editor::has_work(saved, false, false));

  std::vector<std::pair<editor::LayerName, double>> steps;
  const auto note = [&](editor::LayerName layer, double share) {
    steps.emplace_back(layer, share);
  };
  saved = editor::analyze(file, facts, {.on_progress = note}, saved);
  std::set<editor::LayerName> made;
  for (const auto& [layer, share] : steps) made.insert(layer);
  EXPECT_EQ(made, (std::set{editor::LayerName::loudness, editor::LayerName::shots,
                            editor::LayerName::motion, editor::LayerName::faces}));
  EXPECT_EQ(steps.front().second, 0);
  EXPECT_EQ(steps.back().second, 1);
  EXPECT_GT(steps.size(), 10U);
  EXPECT_FALSE(editor::has_work(saved, false, false));
  EXPECT_TRUE(editor::has_work(saved, true, false));
  EXPECT_TRUE(editor::has_work(saved, false, true));
}

/// Hears one sentence per 2 s: "<number>." Fails or stops after some of them.
struct FakeTranscriber : editor::Transcriber {
  FakeTranscriber() : Transcriber("", "") {}

  editor::Ms fail_at = -1;
  std::function<void(editor::Ms)> before_part;
  std::vector<editor::TranscribeOptions> calls;
  /// Per part from the start of the file.
  std::vector<editor::TranscribedPart> languages;

  void transcribe(const fs::path&, editor::Ms duration_ms,
                  const std::function<void(editor::TranscribedPart)>& on_part,
                  const editor::TranscribeOptions& options) override {
    calls.push_back(options);
    for (editor::Ms at = options.from_ms; at < duration_ms; at += 2000) {
      if (before_part) before_part(at);
      editor::throw_if_stopped(options.stop);
      if (at == fail_at) throw std::runtime_error("no memory");
      if (options.on_heard) options.on_heard("heard " + std::to_string(at));
      editor::TranscribedPart part;
      if (const auto n = static_cast<std::size_t>(at / 2000); n < languages.size()) {
        part = languages[n];
      }
      part.sentences = {{at, at + 500, std::to_string(at), {{at, at + 500, std::to_string(at)}}}};
      part.covered_ms = std::min(at + 2000, duration_ms);
      on_part(std::move(part));
    }
  }
};

std::string said(const editor::Layer<editor::TranscriptData>& transcript) {
  std::string all = rfl::enum_to_string(transcript.status);
  if (transcript.covered_ms) all += " to " + std::to_string(*transcript.covered_ms);
  if (transcript.data) {
    all += " " + (transcript.data->language.empty() ? "?" : transcript.data->language) + ":";
    for (const auto& sentence : transcript.data->sentences) all += " " + sentence.text;
  }
  return all;
}

class AnalyzeSpeech : public testing::Test {
 protected:
  void run(const editor::Analyzers& analyzers = {}) {
    editor::Analyzers all = analyzers;
    all.transcriber = &transcriber;
    all.on_change = [this](const editor::FootageLayers& so_far) {
      saved = so_far;
      changes.push_back(said(so_far.transcript));
    };
    saved = editor::analyze(file, facts, all, saved);
  }
  const fs::path file = kMedia / "sound.m4a";
  const editor::MediaFacts facts = editor::probe(file);
  FakeTranscriber transcriber;
  editor::FootageLayers saved;
  std::vector<std::string> changes;
};

TEST_F(AnalyzeSpeech, GrowsPartByPart) {
  ASSERT_GT(facts.duration_ms, 4000);
  std::vector<std::string> heard;
  std::vector<double> shares;
  run({.on_progress =
           [&](editor::LayerName layer, double share) {
             if (layer == editor::LayerName::transcript) shares.push_back(share);
           },
       .on_heard = [&](const std::string& text) { heard.push_back(text); }});
  EXPECT_EQ(changes.at(1), "running to 2000 ?: 0");
  EXPECT_EQ(changes.at(2), "running to 4000 ?: 0 2000");
  EXPECT_TRUE(said(saved.transcript).starts_with("ready en: 0 2000 4000"))
      << said(saved.transcript);
  EXPECT_EQ(heard.at(1), "heard 2000");
  for (const std::string& change : changes) EXPECT_EQ(change.find("heard"), std::string::npos);
  EXPECT_TRUE(std::ranges::is_sorted(shares));
  EXPECT_EQ(shares.back(), 1);
}

TEST_F(AnalyzeSpeech, GoesOnWhereItWasStopped) {
  editor::StopFlag stop = false;
  transcriber.before_part = [&](editor::Ms at) { stop = at == 4000; };
  EXPECT_THROW(run({.stop = &stop}), editor::Stopped);
  EXPECT_EQ(said(saved.transcript), "running to 4000 ?: 0 2000");
  EXPECT_TRUE(editor::has_work(saved, true, false));
  transcriber.before_part = nullptr;
  run();
  EXPECT_EQ(transcriber.calls.at(1).from_ms, 4000);
  EXPECT_TRUE(said(saved.transcript).starts_with("ready en: 0 2000 4000"))
      << said(saved.transcript);
  EXPECT_FALSE(saved.transcript.covered_ms);
}

TEST_F(AnalyzeSpeech, KeepsWhatItHasWhenItFails) {
  transcriber.fail_at = 2000;
  run();
  EXPECT_EQ(said(saved.transcript), "failed to 2000 ?: 0");
  EXPECT_EQ(saved.transcript.error, "no memory");
  EXPECT_FALSE(editor::has_work(saved, true, false));
  transcriber.fail_at = -1;
  run();  // again, by hand
  EXPECT_EQ(transcriber.calls.at(1).from_ms, 2000);
  EXPECT_TRUE(saved.transcript.ready());
  EXPECT_FALSE(saved.transcript.error);
}

TEST_F(AnalyzeSpeech, StartsAgainAfterANewVersion) {
  transcriber.fail_at = 2000;
  run();
  saved.transcript.version = editor::kTranscriptVersion - 1;
  run();
  EXPECT_EQ(transcriber.calls.at(1).from_ms, 0);
}

TEST_F(AnalyzeSpeech, KeepsALanguageOnlyWhenItIsCertain) {
  const auto part = [](const char* language, bool certain) {
    return editor::TranscribedPart{.language = language, .language_is_certain = certain};
  };
  transcriber.languages = {part("no", false), part("de", true)};  // "Hm", then real speech
  transcriber.fail_at = 4000;
  run();
  EXPECT_EQ(changes.at(1), "running to 2000 ?: 0");
  EXPECT_EQ(changes.at(2), "running to 4000 de: 0 2000");
  transcriber.fail_at = -1;
  run();
  EXPECT_EQ(transcriber.calls.at(1).language, "de");

  saved = {};
  transcriber.languages = {part("fr", false)};
  run();
  EXPECT_EQ(saved.transcript.data->language, "fr");  // the best guess there is
}

TEST(Analyze, BothLanesWork) {
  FakeVision vision;
  vision.reply = [](int) { return editor::LlmResponse{"A shot.", {}}; };
  FakeTranscriber transcriber;
  std::mutex mutex;  // `on_thread` runs on the new threads themselves
  int threads = 0;
  const fs::path file = kMedia / "footage.mkv";
  const auto layers = editor::analyze(
      file, editor::probe(file), {.transcriber = &transcriber, .vision = &vision, .on_thread = [&] {
                                    const std::scoped_lock lock(mutex);
                                    ++threads;
                                  }});
  EXPECT_TRUE(layers.transcript.ready());
  EXPECT_TRUE(layers.captions.ready());
  EXPECT_GE(threads, 2);
}

TEST(Analyze, GoesOnWithCaptionsThatWereCutOff) {
  FakeVision vision;
  vision.reply = [](int) { return editor::LlmResponse{"new", {}}; };
  const fs::path file = kMedia / "rotated.mp4";
  editor::FootageLayers layers;
  layers.silences.status = layers.transcript.status = editor::LayerStatus::skipped;
  layers.shots = {.status = editor::LayerStatus::ready, .data = short_shots(201), .version = 1};
  Captions old(201, "old");
  old.back() = std::nullopt;
  layers.captions = {
      .status = editor::LayerStatus::ready, .data = editor::CaptionsData{old}, .version = 1};
  EXPECT_TRUE(editor::has_work(layers, false, true));
  layers = editor::analyze(file, editor::probe(file), {.vision = &vision}, layers);
  EXPECT_EQ(vision.calls, 1);
  EXPECT_EQ(layers.captions.data->captions.back(), "new");
  EXPECT_FALSE(editor::has_work(layers, false, true));
  layers.captions.data->captions.back() = std::nullopt;  // tried, but without result
  EXPECT_FALSE(editor::has_work(layers, false, true));
}

TEST(Analyze, KeepsTheCaptionsFromBeforeItWasStopped) {
  editor::StopFlag stop = false;
  FakeVision vision;
  vision.reply = [&](int call) {
    stop = call >= 5;
    return editor::LlmResponse{"A shot.", {}};
  };
  editor::FootageLayers layers;
  layers.shots = {.status = editor::LayerStatus::ready, .data = short_shots(100)};
  editor::FootageLayers saved;
  const fs::path file = kMedia / "rotated.mp4";
  EXPECT_THROW(
      editor::analyze(file, editor::probe(file),
                      {.vision = &vision,
                       .stop = &stop,
                       .on_change = [&](const editor::FootageLayers& now) { saved = now; }},
                      layers),
      editor::Stopped);
  ASSERT_TRUE(saved.captions.data);
  EXPECT_EQ(saved.captions.status, editor::LayerStatus::running);
  EXPECT_GE(
      std::ranges::count(saved.captions.data->captions, std::optional<std::string>("A shot.")), 5);
}

}  // namespace
