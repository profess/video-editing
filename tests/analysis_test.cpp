// The media layer and the analyzers. Expected values in fixtures/media/expected.json come from
// the web app's analyzers on the same files.
#include <gtest/gtest.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <functional>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "analysis/analyze.hpp"
#include "analysis/captions.hpp"
#include "analysis/shots.hpp"
#include "analysis/silences.hpp"
#include "media/frames.hpp"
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
                               const std::vector<rfl::Generic>& tools, editor::Deadline) override {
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
                      [&](const AVFrame& frame) {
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

TEST(Captions, OneFailedShotDoesNotStopTheOthers) {
  FakeVision vision;
  vision.reply = [](int call) -> editor::LlmResponse {
    if (call == 0) throw editor::LlmError("busy");
    return {"A shot.", {}};
  };
  const editor::ShotsData shots = editor::build_shots({2000, 4000}, 6000);
  const auto data = editor::caption_shots(kMedia / "footage.mkv", shots, vision);
  ASSERT_EQ(data.captions.size(), 3u);
  EXPECT_EQ(std::ranges::count(data.captions, std::optional<std::string>("A shot.")), 2);
  EXPECT_EQ(vision.images, 12u);
}

TEST(Captions, OnlyTheFirst200ShotsAreCaptioned) {
  FakeVision vision;
  vision.reply = [](int) { return editor::LlmResponse{"A shot.", {}}; };
  editor::ShotsData shots;
  shots.items.assign(201, {0, 8, std::nullopt});
  const auto data = editor::caption_shots(kMedia / "rotated.mp4", shots, vision);
  EXPECT_EQ(vision.calls, 200);
  EXPECT_EQ(data.captions.size(), 201u);
  EXPECT_EQ(data.captions.back(), std::nullopt);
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
    return all;
  };
  EXPECT_EQ(status("sound.m4a"), "ready pending skipped skipped ");
  EXPECT_EQ(status("rotated.mp4"), "skipped skipped ready pending ");
}

TEST(Analyze, KeepsFinishedLayersWhenStoppedAndGoesOnFromThere) {
  const fs::path file = kMedia / "footage.mkv";
  const auto facts = editor::probe(file);
  editor::StopFlag stop = false;
  editor::FootageLayers saved;
  const auto stop_at_shots = [&](editor::LayerName layer, const editor::FootageLayers& so_far) {
    saved = so_far;
    stop = layer == editor::LayerName::shots;
  };
  EXPECT_THROW(editor::analyze(file, facts, {.stop = &stop, .on_layer = stop_at_shots}),
               editor::Stopped);
  ASSERT_TRUE(saved.silences.ready());
  EXPECT_TRUE(editor::has_work(saved, false, false));

  std::vector<editor::LayerName> made;
  const auto note = [&](editor::LayerName layer, const editor::FootageLayers&) {
    made.push_back(layer);
  };
  saved = editor::analyze(file, facts, {.on_layer = note}, saved);
  EXPECT_EQ(made, std::vector{editor::LayerName::shots});
  EXPECT_FALSE(editor::has_work(saved, false, false));
  EXPECT_TRUE(editor::has_work(saved, true, false));
  EXPECT_TRUE(editor::has_work(saved, false, true));
}

}  // namespace
