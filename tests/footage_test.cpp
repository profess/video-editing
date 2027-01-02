// What is worked out from the footage index: search over all files, likely mistakes after an edit,
// and repeated takes (plan 14).
#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "footage/edit_issues.hpp"
#include "footage/highlights.hpp"
#include "footage/layer_state.hpp"
#include "footage/retakes.hpp"
#include "footage/search.hpp"
#include "support.hpp"

namespace {

using editor::AssetInfo;
using editor::Clip;
using editor::EditIssue;
using editor::FootageIndexes;
using editor::FootageLayers;
using editor::LayerStatus;
using editor::Ms;
using editor::Sentence;
using editor::Track;
using editor::Word;
using Lines = std::vector<std::string>;
using Place = std::pair<Ms, Ms>;
using Places = std::vector<Place>;

// --- building footage ---

Sentence said(std::vector<Word> words) {
  Sentence sentence{.start_ms = words.front().start_ms, .end_ms = words.back().end_ms};
  for (Word& word : words) {
    word.text = " " + word.text;
    sentence.text += word.text;
  }
  sentence.text.erase(0, 1);
  sentence.words = std::move(words);
  return sentence;
}

/// A sentence whose words take 200 ms each, without pauses.
Sentence speech(Ms start, const std::string& text) {
  std::vector<Word> words;
  std::istringstream in(text);
  for (std::string word; in >> word; start += 200) words.push_back({start, start + 200, word});
  return said(std::move(words));
}

template <class Data>
editor::Layer<Data> ready(Data data) {
  return {.status = LayerStatus::ready, .data = std::move(data)};
}

FootageLayers spoken(std::vector<Sentence> sentences, std::vector<editor::Silence> silences = {}) {
  FootageLayers layers;
  layers.silences = ready(editor::SilencesData{std::move(silences)});
  layers.transcript = ready(editor::TranscriptData{"en", std::move(sentences)});
  return layers;
}

/// Shots of 4 s each.
FootageLayers filmed(const std::vector<std::optional<std::string>>& captions) {
  FootageLayers layers;
  layers.transcript.status = LayerStatus::skipped;
  layers.silences.status = LayerStatus::skipped;
  editor::ShotsData shots;
  for (std::size_t i = 0; i < captions.size(); ++i) {
    const Ms start = static_cast<Ms>(i) * 4000;
    shots.items.push_back({start, start + 4000, std::nullopt});
  }
  layers.shots = ready(std::move(shots));
  layers.captions = ready(editor::CaptionsData{captions});
  return layers;
}

AssetInfo asset(const std::string& id, Ms duration = 60'000, bool has_video = true) {
  return {.id = id,
          .duration_ms = duration,
          .has_audio = true,
          .original_filename = id + ".mp4",
          .has_video = has_video};
}

Clip clip(const std::string& id, const std::string& asset_id, Ms at, Ms in, Ms out) {
  return {.id = id,
          .asset_id = asset_id,
          .timeline_start_ms = at,
          .source_in_ms = in,
          .source_out_ms = out};
}

editor::VideoTrack video(const std::string& id, std::vector<Clip> clips) {
  editor::VideoTrack track;
  track.id = id;
  track.clips = std::move(clips);
  return track;
}
editor::AudioTrack audio(const std::string& id, std::vector<Clip> clips) {
  editor::AudioTrack track;
  track.id = id;
  track.clips = std::move(clips);
  return track;
}
editor::OverlayTrack texts(const std::vector<std::pair<Ms, Ms>>& places) {
  editor::OverlayTrack track;
  track.id = "text";
  std::vector<editor::TextItem> items;
  for (const auto& [start, duration] : places) {
    editor::TextItem item;
    item.id = "t" + std::to_string(items.size() + 1);
    item.text = "x";
    item.timeline_start_ms = start;
    item.duration_ms = duration;
    items.push_back(item);
  }
  track.items = items;
  return track;
}

/// At 30 fps, so a frame is 34 ms.
editor::ProjectDocument document(std::vector<Track> tracks) {
  editor::ProjectDocument result;
  result.settings.fps = editor::IntBetween<24, 240>(30);
  result.tracks = std::move(tracks);
  return result;
}

// --- search ---

class Search : public testing::Test {
 protected:
  /// "file start text" for each match.
  Lines find(const std::string& text,
             editor::FootageQuery::Kind kind = editor::FootageQuery::Kind::any) {
    query.text = text;
    query.kind = kind;
    result = editor::search_footage(query, timeline, assets, indexes);
    Lines lines;
    for (const auto& match : result.matches) {
      lines.push_back(match.asset_id + " " + std::to_string(match.source_in_ms) + " " + match.text);
    }
    return lines;
  }

  std::vector<AssetInfo> assets = {asset("dogs"), asset("talk"), asset("late")};
  FootageIndexes indexes = {
      {"dogs", {"dogs.mp4", filmed({"Two dogs run on a beach", std::nullopt, "A dog sleeps"})}},
      {"talk",
       {"talk.mp4", spoken({speech(0, "This week we look at the beach."),
                            speech(5000, "My dog is, well, on the beach at night.")})}}};
  editor::ProjectDocument timeline = document({video("main", {}), texts({})});
  editor::FootageQuery query;
  editor::FootageSearch result;
};

TEST_F(Search, FindsWordsInSpeechAndCaptions) {
  EXPECT_EQ(find("dog"), (Lines{"dogs 0 Two dogs run on a beach", "dogs 8000 A dog sleeps",
                                "talk 5000 My dog is, well, on the beach at night."}));
  EXPECT_EQ(find("DOGS!", editor::FootageQuery::Kind::speech),
            Lines{"talk 5000 My dog is, well, on the beach at night."});
  EXPECT_EQ(find("dog", editor::FootageQuery::Kind::shots).size(), 2U);
  EXPECT_EQ(find("cat"), Lines{});
  EXPECT_FALSE(result.empty_query);
}

TEST_F(Search, NeedsHalfOfTheWordsThatMatter) {
  EXPECT_EQ(find("dog beach moon palace"),  // two of four; "sleeps" has one
            (Lines{"dogs 0 Two dogs run on a beach",
                   "talk 5000 My dog is, well, on the beach at night."}));
  EXPECT_EQ(find("dog dog dog sleeps").front(), "dogs 8000 A dog sleeps");  // counts words once
  EXPECT_EQ(find("this week"), Lines{"talk 0 This week we look at the beach."});
}

TEST_F(Search, PutsTheWholePhraseFirst) {
  EXPECT_EQ(find("on the beach").front(), "talk 5000 My dog is, well, on the beach at night.");
  EXPECT_EQ(result.total, 3U);
}

TEST_F(Search, SearchesForSmallWordsIfThereIsNothingElse) {
  EXPECT_EQ(find("we"), Lines{"talk 0 This week we look at the beach."});
  EXPECT_EQ(find("?!"), Lines{});
  EXPECT_TRUE(result.empty_query);
}

TEST_F(Search, SaysWhereAMatchIsOnTheTimeline) {
  timeline = document({video("main", {clip("c1", "dogs", 1000, 2000, 5000)}),
                       video("upper", {clip("c2", "dogs", 0, 9000, 9500)}), texts({})});
  find("dog");
  ASSERT_EQ(result.matches[0].on_timeline.size(), 1U);
  EXPECT_EQ(result.matches[0].on_timeline[0].track_id, "main");
  EXPECT_EQ(result.matches[0].on_timeline[0].start_ms, 1000);
  EXPECT_EQ(result.matches[0].on_timeline[0].end_ms, 3000);
  EXPECT_EQ(result.matches[1].on_timeline[0].track_id, "upper");
  EXPECT_TRUE(result.matches[2].on_timeline.empty());
}

TEST_F(Search, FindsEveryClipOfAPicture) {
  AssetInfo logo = asset("logo");
  logo.duration_ms = 5000;
  logo.is_still = true;
  assets.push_back(logo);
  editor::FootageLayers layers = filmed({"A red logo"});
  layers.shots.data->items = {{-editor::kStillReachMs, editor::kStillReachMs, std::nullopt}};
  indexes["logo"] = {"logo.png", layers};
  timeline = document(
      {video("main", {clip("c1", "logo", 0, -3000, -1000), clip("c2", "logo", 2000, 8000, 9000)}),
       texts({})});
  EXPECT_EQ(find("logo"), Lines{"logo 0 A red logo"});
  EXPECT_EQ(result.matches[0].source_out_ms, 5000);
  const auto& shown = result.matches[0].on_timeline;
  ASSERT_EQ(shown.size(), 2U);
  EXPECT_EQ(std::pair(shown[0].start_ms, shown[0].end_ms), std::pair(Ms{0}, Ms{2000}));
  EXPECT_EQ(std::pair(shown[1].start_ms, shown[1].end_ms), std::pair(Ms{2000}, Ms{3000}));
}

TEST_F(Search, NamesFilesThatCouldNotBeSearched) {
  indexes["broken"] = {"broken.mp4", filmed({"A dog"})};
  indexes["broken"].layers.captions = {.status = LayerStatus::failed};
  assets.push_back(asset("broken"));
  find("dog");
  EXPECT_EQ(result.not_indexed_yet, (Lines{"talk.mp4", "late.mp4"}));  // talk: no shots yet
  EXPECT_EQ(result.indexing_failed, Lines{"broken.mp4"});
  find("dog", editor::FootageQuery::Kind::speech);
  EXPECT_EQ(result.not_indexed_yet, Lines{"late.mp4"});
  EXPECT_TRUE(result.indexing_failed.empty());
}

TEST_F(Search, KeepsToTheGivenFilesLimitAndLength) {
  query.asset_ids = {"dogs"};
  query.limit = 1;
  assets[0].duration_ms = 3000;
  EXPECT_EQ(find("dog").size(), 1U);
  EXPECT_EQ(result.total, 2U);
  EXPECT_EQ(result.matches[0].source_out_ms, 3000);
  EXPECT_TRUE(result.not_indexed_yet.empty());
}

TEST(AssetFootage, HasSourceTimes) {
  const FootageIndexes indexes = {
      {"talk",
       {"talk.mp4", spoken({speech(0, "one two"), speech(5000, "three four")}, {{400, 5000}})}}};
  const auto footage = editor::asset_footage(asset("talk", 60'000, false), indexes, 4000, 9000);
  ASSERT_EQ(footage.sentences.size(), 1U);
  EXPECT_EQ(footage.sentences[0].start_ms, 5000);
  ASSERT_EQ(footage.silences.size(), 1U);
  EXPECT_EQ(footage.silences[0].start_ms, 4000);
}

TEST(LayerState, HasThreeKindsOfNothing) {
  FootageLayers layers;
  EXPECT_EQ(describe(layers.transcript), "not indexed yet");
  layers.transcript.status = LayerStatus::failed;
  EXPECT_EQ(describe(layers.transcript), "unknown: indexing failed");
  layers.transcript.status = LayerStatus::skipped;
  EXPECT_EQ(describe(layers.transcript), "none");
  EXPECT_EQ(describe(spoken({}).transcript), "none");
  EXPECT_EQ(describe(spoken({speech(0, "hi")}).transcript), "indexed");
}

/// Speech up to 20 s and one of two captions.
FootageLayers begun(LayerStatus status) {
  FootageLayers layers = filmed({"A dog", std::nullopt});
  layers.captions.status = status;
  layers.transcript = {.status = status,
                       .data = editor::TranscriptData{"", {speech(1000, "my dog")}},
                       .covered_ms = 20'000};
  return layers;
}

TEST(LayerState, SaysHowFarALayerGoes) {
  EXPECT_EQ(describe(begun(LayerStatus::running).transcript),
            "indexed up to 20000 ms, the rest is not indexed yet");
  EXPECT_EQ(describe(begun(LayerStatus::failed).transcript),
            "indexed up to 20000 ms, the rest is unknown: indexing failed");
  EXPECT_EQ(describe(begun(LayerStatus::running).captions),
            "1 of 2 shots described, the rest not yet");
  EXPECT_EQ(describe(begun(LayerStatus::failed).captions),
            "1 of 2 shots described, the rest is unknown: indexing failed");
  EXPECT_EQ(describe(begun(LayerStatus::ready).captions), "indexed");  // the rest was tried

  FootageLayers silent = begun(LayerStatus::running);
  silent.transcript.data->sentences.clear();  // nothing was said so far
  EXPECT_EQ(describe(silent.transcript), "indexed up to 20000 ms, the rest is not indexed yet");
}

TEST_F(Search, ReadsLayersThatAreOnlyBegun) {
  indexes = {{"dogs", {"dogs.mp4", begun(LayerStatus::running)}}};
  assets = {asset("dogs")};
  EXPECT_EQ(find("dog"), (Lines{"dogs 0 A dog", "dogs 1000 my dog"}));
  EXPECT_EQ(result.partly_indexed,
            (Lines{"dogs.mp4: speech indexed up to 20000 ms, the rest is not indexed yet",
                   "dogs.mp4: 1 of 2 shots described, the rest not yet"}));
  EXPECT_TRUE(result.not_indexed_yet.empty());
  find("dog", editor::FootageQuery::Kind::speech);
  EXPECT_EQ(result.partly_indexed.size(), 1U);
}

TEST(TimelineFootage, HasWhatThereIsOfEachLayer) {
  const FootageIndexes indexes = {{"a", {"a.mp4", begun(LayerStatus::running)}}};
  const Track track = video("main", {clip("c", "a", 0, 0, 8000), clip("d", "a", 8000, 0, 8000)});
  const auto footage = editor::map_to_timeline(track, indexes);
  EXPECT_EQ(footage.sentences.size(), 2U);
  EXPECT_EQ(footage.shots.at(0).caption, "A dog");
  EXPECT_TRUE(footage.pending.empty());
  EXPECT_EQ(footage.partly.size(), 2U);  // once per file and layer
  EXPECT_EQ(footage.partly_indexed("captions"),
            Lines{"a.mp4: 1 of 2 shots described, the rest not yet"});
}

TEST(TimelineFootage, MovesEverythingWithTheSpeed) {
  FootageLayers layers = filmed({"A dog", "A cat"});
  layers.transcript = ready(editor::TranscriptData{"en", {speech(1000, "Hello there")}});
  layers.silences = ready(editor::SilencesData{{{2000, 3000}}});
  const FootageIndexes indexes = {{"a", {"a.mp4", layers}}};
  Clip slow = clip("c", "a", 1000, 2000, 6000);
  slow.retime = editor::Retime{editor::SpeedPercent(50), 8000};
  auto footage = editor::map_to_timeline(video("main", {slow}), indexes);
  EXPECT_TRUE(footage.sentences.empty());  // said before the in point
  ASSERT_EQ(footage.silences.size(), 1U);  // from 0 to 1000 in the clip's source, at half speed
  EXPECT_EQ(footage.silences[0].start_ms, 1000);
  EXPECT_EQ(footage.silences[0].end_ms, 3000);
  ASSERT_EQ(footage.shots.size(), 2U);
  EXPECT_EQ(footage.shots[0].start_ms, 1000);
  EXPECT_EQ(footage.shots[0].end_ms, 5000);
  EXPECT_EQ(footage.shots[1].end_ms, 9000);

  Clip fast = clip("c", "a", 0, 0, 8000);
  fast.retime = editor::Retime{editor::SpeedPercent(200), 4000};
  footage = editor::map_to_timeline(video("main", {fast}), indexes);
  ASSERT_EQ(footage.sentences.size(), 1U);
  const std::vector<editor::Word> usual =
      editor::map_to_timeline(video("main", {clip("c", "a", 0, 0, 8000)}), indexes).words();
  const std::vector<editor::Word> words = footage.words();
  ASSERT_EQ(words.size(), usual.size());
  for (std::size_t i = 0; i < words.size(); ++i) {
    EXPECT_NEAR(static_cast<double>(words[i].start_ms), usual[i].start_ms / 2.0, 1);
    EXPECT_NEAR(static_cast<double>(words[i].end_ms), usual[i].end_ms / 2.0, 1);
  }
  // Nobody understands a word at five times the speed, so it has no sound.
  fast.retime = editor::Retime{editor::SpeedPercent(500), 1600};
  footage = editor::map_to_timeline(video("main", {fast}), indexes);
  EXPECT_TRUE(footage.sentences.empty());
  EXPECT_TRUE(footage.silences.empty());

  // What a muted clip says may still be what the user means.
  Clip muted = clip("c", "a", 0, 0, 8000);
  muted.muted = editor::ClipMuted(true);
  footage = editor::map_to_timeline(video("main", {muted}), indexes);
  EXPECT_EQ(footage.sentences.size(), 1U);
  EXPECT_EQ(footage.silences.size(), 1U);
}

// --- highlights ---

FootageLayers measured(std::vector<int> loudness, std::vector<int> motion) {
  FootageLayers layers;
  layers.loudness = ready(editor::LoudnessData{-200, std::move(loudness)});
  layers.motion = ready(editor::MotionData{std::move(motion)});
  return layers;
}

/// `count` windows of `base`, with `value` in five windows from each place on.
std::vector<int> bumps(std::size_t count, int base, int value, const std::vector<int>& places) {
  std::vector<int> windows(count, base);
  for (const int place : places) {
    std::fill_n(windows.begin() + place, 5, value);
  }
  return windows;
}

Places highlights(const FootageLayers& layers, Ms gap = 2000, std::size_t limit = 20) {
  Places found;  // time and score in percent
  for (const auto& highlight : editor::find_highlights(asset("a", 20'000), layers, gap, limit)) {
    found.emplace_back(highlight.at_ms, std::lround(100 * highlight.score));
  }
  return found;
}

TEST(Highlights, AreWhereItIsLoudAndMuchMoves) {
  // 5 s: loud and moving. 10 s: only loud. 15 s: only moving. Equal ones by time.
  const auto layers = measured(bumps(200, -400, -100, {50, 100}), bumps(200, 0, 3000, {50, 150}));
  EXPECT_EQ(highlights(layers), (Places{{5250, 100}, {10'250, 50}, {15'250, 50}}));
  EXPECT_EQ(highlights(layers, 2000, 1), (Places{{5250, 100}}));
  EXPECT_EQ(highlights(layers, 6000), (Places{{5250, 100}, {15'250, 50}}));
}

TEST(Highlights, HaveTheirSurroundingsWithinTheFile) {
  const auto found = editor::find_highlights(
      asset("a", 20'000), measured(bumps(200, -400, -100, {3, 195}), {}), 2000, 20);
  ASSERT_EQ(found.size(), 2U);
  EXPECT_EQ(found[0].source_in_ms, 0);
  EXPECT_EQ(found[0].source_out_ms, 2050);
  EXPECT_EQ(found[1].source_in_ms, 18'250);
  EXPECT_EQ(found[1].source_out_ms, 20'000);
}

TEST(Highlights, NeedADifference) {
  EXPECT_EQ(highlights({}), Places{});
  // Nearly even: under 1 LU and under 0.1 % of the picture.
  EXPECT_EQ(highlights(measured(bumps(200, -400, -391, {50}), bumps(200, 0, 9, {50}))), Places{});
  EXPECT_EQ(highlights(measured(bumps(200, -400, -390, {50}), {})), (Places{{5250, 50}}));
}

TEST(Highlights, TheBestOfALongFileStillDiffer) {
  // The 99th percentile is 100, as 20 windows have at least that. 150 counts 1.5, 900 only 2.
  std::vector<int> motion = bumps(1000, 0, 100, {100, 200});
  std::fill_n(motion.begin() + 300, 5, 150);
  std::fill_n(motion.begin() + 400, 5, 900);
  const auto found = editor::find_highlights(asset("a", 100'000), measured({}, motion), 2000, 20);
  ASSERT_EQ(found.size(), 4U);
  EXPECT_EQ(found[0].at_ms, 40'250);
  EXPECT_DOUBLE_EQ(found[0].score, 1);
  EXPECT_DOUBLE_EQ(found[1].score, 0.75);
  EXPECT_DOUBLE_EQ(found[2].score, 0.5);
}

// --- issues ---

class Issues : public testing::Test {
 protected:
  /// "rule item start-end".
  static Lines describe(const std::vector<EditIssue>& issues) {
    Lines lines;
    for (const EditIssue& issue : issues) {
      lines.push_back(issue.rule + " " + issue.item_id + " " + std::to_string(issue.start_ms) +
                      "-" + std::to_string(issue.end_ms));
    }
    return lines;
  }
  std::vector<EditIssue> find(const editor::ProjectDocument& doc) const {
    return editor::find_issues(doc, indexes, assets);
  }
  Lines issues(std::vector<Track> tracks) const {
    return describe(find(document(std::move(tracks))));
  }
  Lines fresh(std::vector<Track> before, std::vector<Track> after) const {
    return describe(editor::new_issues(find(document(std::move(before))),
                                       find(document(std::move(after))), 34));
  }

  std::vector<AssetInfo> assets = {asset("a", 10'000), asset("silent", 10'000)};
  /// "trick" at 5060 to 5460, and quiet from 7000 to 8000 although "word" claims 7600 to 8400.
  FootageIndexes indexes = {
      {"a",
       {"a.mp4", spoken({said({{5060, 5460, "trick"}, {7600, 8400, "word"}})}, {{7000, 8000}})}}};
};

TEST_F(Issues, FindsCutsInsideWords) {
  const auto found = find(document({video("main", {clip("c", "a", 0, 5200, 6000)})}));
  ASSERT_EQ(describe(found), Lines{"cut_in_word c 0-260"});
  EXPECT_EQ(
      found[0].message,
      "Clip c starts inside the word \"trick\" (source 5200 ms; the word is at 5060-5460 ms).");
  EXPECT_EQ(issues({video("main", {clip("c", "a", 0, 4000, 5300)})}),
            Lines{"cut_in_word c 1060-1460"});
}

TEST_F(Issues, AllowsCutsThatHurtNoWord) {
  const auto main = [&](std::vector<Clip> clips) {
    return issues({video("main", std::move(clips))});
  };
  EXPECT_EQ(main({clip("c", "a", 0, 5140, 6000)}), Lines{});  // 80 ms from its start
  EXPECT_EQ(main({clip("c", "a", 0, 5141, 6000)}).size(), 1U);
  EXPECT_EQ(main({clip("c", "a", 0, 8020, 9000)}), Lines{});  // near a silence
  EXPECT_EQ(main({clip("c", "a", 0, 8021, 9000)}).size(), 1U);
  EXPECT_EQ(main({clip("c", "silent", 0, 5200, 6000)}), Lines{});
  // A split removes nothing; a gap or another source time does.
  EXPECT_EQ(main({clip("c", "a", 0, 4000, 5200), clip("d", "a", 1200, 5200, 6000)}), Lines{});
  EXPECT_EQ(main({clip("c", "a", 0, 4000, 5200), clip("d", "a", 1300, 5200, 6000)}).size(), 3U);

  editor::VideoTrack muted = video("main", {clip("c", "a", 0, 5200, 6000)});
  muted.muted = editor::MutedVideo(true);
  EXPECT_EQ(issues({muted}), Lines{});
  EXPECT_EQ(issues({audio("sound", {clip("c", "a", 0, 5200, 6000)})}).size(), 1U);
  // Nobody hears a clip that is muted, or much too fast.
  Clip quiet = clip("c", "a", 0, 5200, 6000);
  quiet.muted = editor::ClipMuted(true);
  EXPECT_EQ(main({quiet}), Lines{});
  Clip fast = clip("c", "a", 0, 5200, 6000);
  fast.retime = editor::Retime{editor::SpeedPercent(500), 160};
  EXPECT_EQ(issues({video("main", {fast})}).size(), 1U);  // only that it is short
  // At 200 % "trick" is at half its distance from the cut, and reaches past the clip.
  fast = clip("c", "a", 1000, 5200, 6000);
  fast.retime = editor::Retime{editor::SpeedPercent(200), 400};
  EXPECT_EQ(issues({video("main", {clip("x", "silent", 0, 0, 1000), fast})}),
            Lines{"cut_in_word c 930-1130"});
  fast = clip("c", "a", 0, 4300, 5300);
  fast.retime = editor::Retime{editor::SpeedPercent(200), 500};
  EXPECT_EQ(main({fast}), Lines{"cut_in_word c 380-580"});
  assets[0].duration_ms = 5300;  // the file itself ends in the word
  EXPECT_EQ(main({clip("c", "a", 0, 4000, 5300)}), Lines{});
}

/// A rectangle over the whole canvas.
editor::ShapeItem background(const std::string& id, Ms start, Ms duration) {
  editor::ShapeItem shape{.id = id,
                          .shape = editor::ShapeKind::make<"rectangle">(),
                          .timeline_start_ms = start,
                          .duration_ms = duration,
                          .style = {}};
  using Size = editor::DecimalBetween<0.1, 300>;
  shape.style.width_percent = std::optional(Size(100.0));
  shape.style.height_percent = std::optional(Size(100.0));
  return shape;
}
editor::OverlayTrack shapes(std::vector<editor::ShapeItem> items) {
  editor::OverlayTrack track;
  track.id = "shapes";
  track.shapes = std::optional(std::move(items));
  return track;
}

TEST_F(Issues, ALogoIsNotAPicture) {
  AssetInfo logo = asset("logo", 5000);
  logo.is_still = true;
  logo.transparent_permille = 500;
  AssetInfo photo = logo;
  photo.id = "photo";
  photo.transparent_permille = 10;
  assets.push_back(logo);
  assets.push_back(photo);
  const editor::VideoTrack main =
      video("main", {clip("c", "silent", 0, 0, 1000), clip("d", "silent", 3000, 0, 1000)});
  const Lines gap = {"no_picture  1000-3000"};
  EXPECT_EQ(issues({main, video("upper", {clip("l", "logo", 0, 0, 9000)})}), gap);
  Clip over = clip("l", "photo", 0, 0, 4000);
  EXPECT_EQ(issues({main, video("upper", {over})}), Lines{});
  over.scale_percent = std::optional(editor::IntBetween<10, 1000>(99));
  EXPECT_EQ(issues({main, video("upper", {over})}), gap);
  over.scale_percent = editor::ScalePercent{};
  over.animations = std::optional(std::vector{
      editor::Animation{.property = editor::AnimatedProperty::make<"scale_percent">(),
                        .keyframes = {{.at_ms = 0, .value = 110}, {.at_ms = 900, .value = 90}}}});
  EXPECT_EQ(issues({main, video("upper", {over})}), gap);
  // On the main track it is what there is to see.
  EXPECT_EQ(issues({video("main", {clip("l", "logo", 0, 0, 4000)}), texts({{0, 4000}})}), Lines{});
}

TEST_F(Issues, ABackgroundIsAPicture) {
  const editor::VideoTrack main =
      video("main", {clip("c", "silent", 0, 0, 1000), clip("d", "silent", 3000, 0, 1000)});
  const Lines gap = {"no_picture  1000-3000"};
  EXPECT_EQ(issues({shapes({background("b", 0, 4000)}), main}), Lines{});
  EXPECT_EQ(issues({main, shapes({background("b", 0, 4000)}), texts({{1000, 2000}})}), Lines{});
  const auto with = [&](const auto& change) {
    editor::ShapeItem shape = background("b", 0, 4000);
    change(shape);
    return issues({main, shapes({shape})});
  };
  using Shape = editor::ShapeItem;
  EXPECT_EQ(with([](Shape& s) { s.shape = editor::ShapeKind::make<"star">(); }), gap);
  EXPECT_EQ(with([](Shape& s) { s.style.filled = std::optional(false); }), gap);
  EXPECT_EQ(with([](Shape& s) { s.style.height_percent = editor::ShapeHeight{}; }), gap);
  EXPECT_EQ(with([](Shape& s) {
              s.style.opacity_percent = std::optional(editor::IntBetween<0, 100>(50));
            }),
            gap);
  editor::OverlayTrack hidden = shapes({background("b", 0, 4000)});
  hidden.hidden = editor::HiddenOverlay(true);
  EXPECT_EQ(issues({main, hidden}), gap);
}

TEST_F(Issues, FindsShapesAfterTheLastPicture) {
  editor::ShapeItem bar = background("bar", 0, 1500);
  bar.style.height_percent = std::optional(editor::DecimalBetween<0.1, 300>(1.5));
  const auto found =
      find(document({video("main", {clip("c", "silent", 0, 0, 1000)}), shapes({bar})}));
  ASSERT_EQ(describe(found), Lines{"text_past_video bar 1000-1500"});
  EXPECT_EQ(found[0].message, "Shape bar ends at 1500 ms, after the last picture at 1000 ms.");
}

TEST_F(Issues, FindsSliversThatAreSeenOrHeard) {
  const std::vector<Clip> sliver = {clip("c", "silent", 0, 0, 3000),
                                    clip("d", "silent", 3000, 0, 199)};
  EXPECT_EQ(issues({video("main", sliver)}), Lines{"short_clip d 3000-3199"});
  editor::VideoTrack hidden = video("v2", sliver);
  hidden.hidden = editor::HiddenVideo(true);
  EXPECT_EQ(issues({video("main", {sliver[0]}), hidden}), Lines{});
}

TEST_F(Issues, FindsGapsInThePicture) {
  EXPECT_EQ(issues({video("main",
                          {clip("c", "silent", 1000, 0, 1000), clip("d", "silent", 5000, 0, 1000)}),
                    video("v2", {clip("e", "silent", 2000, 0, 2000)})}),
            (Lines{"no_picture  0-1000", "no_picture  4000-5000"}));
  EXPECT_EQ(issues({video("main", {clip("c", "silent", 33, 0, 1000)})}), Lines{});  // under a frame
  EXPECT_EQ(issues({video("main", {}), audio("music", {clip("m", "silent", 5000, 0, 1000)}),
                    texts({{0, 1000}})}),
            Lines{});  // no picture at all: nothing to compare with
}

TEST_F(Issues, FindsTextAfterThePicture) {
  const Track main = video("main", {clip("c", "silent", 0, 0, 3000)});
  EXPECT_EQ(issues({main, texts({{2000, 1000}, {2500, 1000}, {4000, 500}})}),
            (Lines{"text_past_video t2 3000-3500", "text_past_video t3 4000-4500"}));
}

TEST_F(Issues, FindsMusicThatFadesOutAfterThePicture) {
  const Track main = video("main", {clip("c", "silent", 0, 0, 3000)});
  Clip music = clip("m", "silent", 0, 0, 8000);
  EXPECT_EQ(issues({main, audio("music", {music})}), Lines{});  // it may just go on
  music.fade_out_ms = editor::FadeOut(rfl::Validator<Ms, rfl::Minimum<0>>(1000));
  EXPECT_EQ(issues({main, audio("music", {music})}), Lines{"fade_past_video m 3000-8000"});
  EXPECT_EQ(fresh({main, audio("music", {music})}, {main, audio("music", {music})}), Lines{});
  editor::AudioTrack muted = audio("music", {music});
  muted.muted = decltype(muted.muted)(true);
  EXPECT_EQ(issues({main, muted}), Lines{});
  music.source_out_ms = 3000;
  EXPECT_EQ(issues({main, audio("music", {music})}), Lines{});
}

TEST_F(Issues, OldOnesAreNotNew) {
  const Clip cut = clip("c", "a", 0, 5200, 6000);
  const Track before = video("main", {cut});
  // Moved, on its own or by an insert, and even with a new id.
  EXPECT_EQ(fresh({before}, {video("main", {clip("c", "a", 0, 5200, 6000)})}), Lines{});
  EXPECT_EQ(
      fresh({before},
            {video("main", {clip("n", "silent", 0, 0, 500), clip("x", "a", 500, 5200, 6000)})}),
      Lines{});
  // The same file cut the same way on a second track: the clip that wasn't there.
  EXPECT_EQ(fresh({before}, {video("main", {cut}), video("v2", {clip("n", "a", 0, 5200, 6000)})}),
            Lines{"cut_in_word n 0-260"});
  EXPECT_EQ(fresh({before}, {video("main", {clip("c", "a", 0, 5250, 6000)})}),
            Lines{"cut_in_word c 0-210"});  // cut somewhere else in the word
}

TEST_F(Issues, GapsAreNewOnlyIfThereIsMoreEmptyTime) {
  const Clip first = clip("a", "silent", 0, 0, 1000);
  const Clip last = clip("z", "silent", 9000, 0, 1000);
  const Clip middle = clip("m", "silent", 4000, 0, 1000);
  EXPECT_EQ(fresh({video("main", {first, last})}, {video("main", {first, middle, last})}), Lines{});
  EXPECT_EQ(fresh({video("main", {first, middle, last})}, {video("main", {first, last})}),
            Lines{"no_picture  1000-9000"});
  // An old gap of 3000 that moved, and a new one.
  EXPECT_EQ(fresh({video("main", {first, middle})},
                  {video("main", {first, clip("m", "silent", 2000, 0, 1000),
                                  clip("n", "silent", 6000, 0, 1000)})}),
            Lines{"no_picture  1000-2000"});
}

TEST_F(Issues, TextIsNewWhenItSticksOutFurther) {
  const auto with = [&](Ms picture) {
    return std::vector<Track>{video("main", {clip("c", "silent", 0, 0, picture)}),
                              texts({{0, 3000}})};
  };
  EXPECT_EQ(fresh(with(3000), with(2000)), Lines{"text_past_video t1 2000-3000"});
  EXPECT_EQ(fresh(with(2000), with(1500)), Lines{"text_past_video t1 1500-3000"});
  EXPECT_EQ(fresh(with(2000), with(1990)), Lines{});
  EXPECT_EQ(fresh(with(2000), with(2500)), Lines{});
}

// --- retakes ---

class Retakes : public testing::Test {
 protected:
  /// The texts of each group's takes, joined with " | ".
  Lines find(std::vector<Clip> clips, std::vector<Sentence> sentences,
             std::vector<editor::Silence> silences = {}) {
    const Track track = video("main", std::move(clips));
    const FootageIndexes indexes = {
        {"a", {"a.mp4", spoken(std::move(sentences), std::move(silences))}}};
    groups = editor::find_retakes(track, editor::map_to_timeline(track, indexes));
    Lines lines;
    for (const auto& group : groups) {
      std::string line;
      for (const auto& take : group.takes) line += (line.empty() ? "" : " | ") + take.text;
      lines.push_back(line);
    }
    return lines;
  }
  Lines find(std::vector<Sentence> sentences, std::vector<editor::Silence> silences = {}) {
    return find({clip("c", "a", 0, 0, 100'000)}, std::move(sentences), std::move(silences));
  }
  Places cuts() const {
    Places places;
    for (const auto& group : groups) {
      for (const auto& take : group.takes) places.emplace_back(take.cut_start_ms, take.cut_end_ms);
    }
    return places;
  }

  std::vector<editor::RetakeGroup> groups;
};

TEST_F(Retakes, FindsALineSaidAgain) {
  EXPECT_EQ(find({speech(0, "The first tip is to keep your videos short."),
                  speech(3000, "The first tip is to keep your videos short and simple."),
                  speech(7000, "The second tip is another one.")}),
            Lines{"The first tip is to keep your videos short. | "
                  "The first tip is to keep your videos short and simple."});
  // The first take and the pause after it; the last one goes until the next line.
  EXPECT_EQ(cuts(), (Places{{0, 3000}, {3000, 7000}}));
}

TEST_F(Retakes, FindsTakesWithoutPunctuationByTheirPause) {
  EXPECT_EQ(find({said({{0, 200, "so"},
                        {200, 500, "today"},
                        {1500, 1700, "so"},
                        {1700, 1900, "today"},
                        {1900, 2100, "we're"},
                        {2100, 2300, "going"},
                        {2300, 2500, "to"},
                        {2500, 2700, "look"}})}),
            Lines{"so today | so today we're going to look"});
  EXPECT_EQ(cuts()[0], (Place(0, 1500)));
  // Words that touch, but with a detected silence between them.
  EXPECT_EQ(find({said({{0, 300, "so"},
                        {300, 600, "today"},
                        {600, 900, "so"},
                        {900, 1200, "today"},
                        {1200, 1500, "yes"}})},
                 {{500, 700}})
                .size(),
            1U);
}

TEST_F(Retakes, IgnoresFillersAndCutsThemToo) {
  EXPECT_EQ(find({speech(0, "We always check the sound."), speech(1600, "Um,"),
                  speech(2300, "we always um check the sound."), speech(4000, "Done now.")}),
            Lines{"We always check the sound. | we always um check the sound."});
  EXPECT_EQ(cuts()[0], (Place(0, 2300)));
}

TEST_F(Retakes, FindsThreeTakes) {
  EXPECT_EQ(find({speech(0, "One two three four five."), speech(2000, "One two three four five."),
                  speech(4000, "One two three four six five.")})
                .size(),
            1U);
  EXPECT_EQ(groups[0].takes.size(), 3U);
}

TEST_F(Retakes, JoinsALineSaidWithAPause) {
  EXPECT_EQ(
      find({speech(0, "always check your sound"), speech(2000, "before you start a recording"),
            speech(6000, "always check your sound before you start a recording")}),
      Lines{"always check your sound before you start a recording | "
            "always check your sound before you start a recording"});
  EXPECT_EQ(cuts()[0], (Place(0, 6000)));
}

TEST_F(Retakes, WorksAcrossCuts) {
  const std::vector<Sentence> lines = {speech(0, "The first tip is short."),
                                       speech(4000, "The first tip is very short.")};
  // The silence from 1000 to 4000 was cut out.
  EXPECT_EQ(
      find({clip("c", "a", 0, 0, 1000), clip("d", "a", 1000, 4000, 5400)}, lines, {{1000, 4000}})
          .size(),
      1U);
  EXPECT_EQ(cuts(), (Places{{0, 1000}, {1000, 2400}}));  // whole clips
  // A split in the middle of a take changes nothing.
  EXPECT_EQ(find({clip("c", "a", 0, 0, 500), clip("d", "a", 500, 500, 9000)}, lines).size(), 1U);
  EXPECT_EQ(cuts()[0], (Place(0, 4000)));
}

TEST_F(Retakes, KeepsFootageWithoutSpeech) {
  const std::vector<Sentence> lines = {speech(0, "One two three four."),
                                       speech(2000, "One two three four."),
                                       speech(62'000, "Something else entirely now.")};
  find(lines, {{2900, 3600}});
  EXPECT_EQ(cuts()[1], (Place(2000, 2900)));  // up to the silence, not for a minute
  find(lines);
  EXPECT_EQ(cuts()[1], (Place(2000, 2800)));  // or the last word
  find({clip("c", "a", 0, 0, 3000)}, lines);
  EXPECT_EQ(cuts()[1], (Place(2000, 3000)));  // or the end of the clip
}

TEST_F(Retakes, StartsAtTheClipIfOnlyAMomentIsBeforeTheTake) {
  const std::vector<Sentence> lines = {speech(1000, "One two three four."),
                                       speech(3000, "One two three four.")};
  find({clip("c", "a", 0, 700, 9000)}, lines);
  EXPECT_EQ(cuts()[0], (Place(0, 2300)));
  find({clip("c", "a", 0, 699, 9000)}, lines);
  EXPECT_EQ(cuts()[0], (Place(301, 2301)));
}

TEST_F(Retakes, FindsALineInsideALongerOne) {
  EXPECT_EQ(find({speech(0, "The best camera is free."),
                  speech(2000, "The thing I always tell people is the best camera is free.")})
                .size(),
            1U);
}

TEST_F(Retakes, LeavesOtherLinesAlone) {
  EXPECT_EQ(find({speech(0, "This is the one."), speech(2000, "This device is on the left side.")}),
            Lines{});
  EXPECT_EQ(find({speech(0, "Never mind."), speech(2000, "Something else."),
                  speech(4000, "Never mind.")}),
            Lines{});  // short lines count only right after each other
  EXPECT_EQ(find({speech(0, "One two three four."), speech(91'000, "One two three four.")}),
            Lines{});
}

}  // namespace
