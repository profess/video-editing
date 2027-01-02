#include "footage/edit_issues.hpp"

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <tuple>
#include <utility>

#include "document/animation.hpp"
#include "document/masks.hpp"
#include "document/properties.hpp"
#include "document/shapes.hpp"
#include "document/text.hpp"
#include "document/time_map.hpp"

namespace editor {
namespace {

constexpr Ms kInsideWord = 80;
constexpr Ms kNearSilence = 20;
constexpr Ms kShortClip = 200;

std::string number(Ms ms) { return std::to_string(ms); }

bool is_hidden(const Track& track) {
  return track.visit([](const auto& t) {
    if constexpr (requires { t.hidden; }) return t.hidden.value().value();
    return false;
  });
}

/// The word that a cut at `edge` runs through; null if there is none, or a silence is there.
const Word* cut_word(const FootageLayers& layers, Ms edge) {
  const TranscriptData* speech = layers.transcript.available();
  if (!speech) return nullptr;
  if (const SilencesData* silences = layers.silences.ready()) {
    for (const Silence& silence : silences->items) {
      if (edge >= silence.start_ms - kNearSilence && edge <= silence.end_ms + kNearSilence) {
        return nullptr;
      }
    }
  }
  for (const Sentence& sentence : speech->sentences) {
    for (const Word& word : sentence.words) {
      if (edge > word.start_ms + kInsideWord && edge < word.end_ms - kInsideWord) return &word;
    }
  }
  return nullptr;
}

/// Whether `b` goes on where `a` ends, on the timeline and in the file.
bool goes_on(const Clip& a, const Clip& b) {
  return end_ms(a) == b.timeline_start_ms && a.asset_id == b.asset_id &&
         a.source_out_ms == b.source_in_ms && is_disabled(a) == is_disabled(b) &&
         speed_percent(a) == speed_percent(b) && !has_time_map(a) && !has_time_map(b);
}

void find_cut_words(const std::vector<Clip>& clips, const FootageIndexes& indexes,
                    const std::vector<AssetInfo>& assets, std::vector<EditIssue>& issues) {
  for (std::size_t i = 0; i < clips.size(); ++i) {
    const Clip& clip = clips[i];
    // With points the source times say nothing about the edges.
    if (is_silent(clip) || is_disabled(clip) || has_time_map(clip)) continue;
    const auto index = indexes.find(clip.asset_id);
    if (index == indexes.end()) continue;
    const AssetInfo* asset = find_asset(assets, clip.asset_id);
    const auto check = [&](Ms edge, const char* side, const char* verb) {
      const Word* word = cut_word(index->second.layers, edge);
      if (!word) return;
      // Not `timeline_at`, which ends at the clip: a cut word reaches past it.
      const auto on_timeline = [&](Ms source) {
        const Ms from_in = (source - clip.source_in_ms) * 100;
        const Ms speed = speed_percent(clip);
        return clip.timeline_start_ms +
               (from_in < 0 ? -divide(-from_in, speed) : divide(from_in, speed));
      };
      issues.push_back({.rule = "cut_in_word",
                        .item_id = clip.id,
                        .start_ms = std::max<Ms>(on_timeline(word->start_ms), 0),
                        .end_ms = on_timeline(word->end_ms),
                        .message = "Clip " + clip.id + " " + verb + " inside the word \"" +
                                   strip(word->text) + "\" (source " + number(edge) +
                                   " ms; the word is at " + number(word->start_ms) + "-" +
                                   number(word->end_ms) + " ms).",
                        .key = clip.asset_id + "|" + side + "|" + number(edge)});
    };
    const bool continues = i > 0 && goes_on(clips[i - 1], clip);
    if (clip.source_in_ms > 0 && !continues) check(clip.source_in_ms, "in", "starts");
    const bool continued = i + 1 < clips.size() && goes_on(clip, clips[i + 1]);
    const bool at_end = asset && clip.source_out_ms >= asset->duration_ms;
    if (!at_end && !continued) check(clip.source_out_ms, "out", "ends");
  }
}

/// Whether a clip of a video track can be all there is to see. A logo isn't.
bool is_picture(const Clip& clip, bool on_main, const std::vector<AssetInfo>& assets) {
  const AssetInfo* asset = find_asset(assets, clip.asset_id);
  if (on_main || !asset || !asset->is_still) return true;
  if (asset->transparent_permille > kOpaquePermille) return false;
  int scale = scale_percent(clip);
  if (const auto* keyframes = keyframes_of(clip, "scale_percent")) {
    scale = std::ranges::min(*keyframes, {}, &Keyframe::value).value;
  }
  return scale >= 100;
}

/// Where no visible track has a picture, before the end of the last one.
std::vector<std::pair<Ms, Ms>> empty_ranges(std::vector<std::pair<Ms, Ms>> shown, Ms one_frame) {
  std::ranges::sort(shown);
  std::vector<std::pair<Ms, Ms>> gaps;
  Ms covered = 0;
  for (const auto& [start, end] : shown) {
    if (start - covered >= one_frame) gaps.emplace_back(covered, start);
    covered = std::max(covered, end);
  }
  return gaps;
}

Ms length(const EditIssue& issue) { return issue.end_ms - issue.start_ms; }

using Pointers = std::vector<const EditIssue*>;

/// The issues of one rule and key that are more than before: first those of clips that had none,
/// then the later ones.
void add_surplus(const Pointers& before, Pointers after, std::set<const EditIssue*>& fresh) {
  if (after.size() <= before.size()) return;
  std::set<std::string> known;
  for (const EditIssue* issue : before) known.insert(issue->item_id);
  std::ranges::stable_sort(after, {}, [&](const EditIssue* issue) {
    return std::pair(known.contains(issue->item_id), -issue->start_ms);
  });
  fresh.insert(after.begin(),
               after.begin() + static_cast<std::ptrdiff_t>(after.size() - before.size()));
}

}  // namespace

std::vector<EditIssue> find_issues(const ProjectDocument& document, const FootageIndexes& indexes,
                                   const std::vector<AssetInfo>& assets) {
  std::vector<EditIssue> issues;
  std::vector<std::pair<Ms, Ms>> shown;
  const auto main = std::ranges::find_if(document.tracks, is_video);
  for (const Track& track : document.tracks) {
    const std::vector<Clip>* clips = clips_of(track);
    if (!clips) {
      if (is_hidden(track)) continue;
      for (const ShapeItem& shape : shapes_of(track)) {
        if (is_background(shape)) shown.emplace_back(shape.timeline_start_ms, end_ms(shape));
      }
      continue;
    }
    if (!is_muted(track)) find_cut_words(*clips, indexes, assets, issues);
    const bool counts = is_video(track) ? !is_hidden(track) : !is_muted(track);
    if (!counts) continue;
    for (const Clip& clip : *clips) {
      if (is_disabled(clip)) continue;
      if (is_video(track) && is_picture(clip, &track == std::to_address(main), assets)) {
        shown.emplace_back(clip.timeline_start_ms, end_ms(clip));
      }
      if (shows_unsearched(clip)) {
        issues.push_back({.rule = "faces_not_searched",
                          .item_id = clip.id,
                          .start_ms = clip.timeline_start_ms,
                          .end_ms = end_ms(clip),
                          .message = "Clip " + clip.id + " at " + number(clip.timeline_start_ms) +
                                     " ms has blurred faces, but now shows a part of its file that "
                                     "wasn't searched for them, and there the whole picture is "
                                     "blurred. Call blur_faces for it again.",
                          .key = clip.id});
      }
      if (duration_ms(clip) >= kShortClip) continue;
      issues.push_back({.rule = "short_clip",
                        .item_id = clip.id,
                        .start_ms = clip.timeline_start_ms,
                        .end_ms = end_ms(clip),
                        .message = "Clip " + clip.id + " at " + number(clip.timeline_start_ms) +
                                   " ms is only " + number(duration_ms(clip)) + " ms long.",
                        .key = clip.asset_id + "|" + number(clip.source_in_ms) + "|" +
                               number(clip.source_out_ms)});
    }
  }

  if (!shown.empty()) {
    for (const auto& [start, end] : empty_ranges(shown, min_duration_ms(document))) {
      issues.push_back(
          {.rule = "no_picture",
           .item_id = "",
           .start_ms = start,
           .end_ms = end,
           .message = "There is no picture from " + number(start) + " to " + number(end) + " ms.",
           .key = ""});
    }
    const Ms last = std::ranges::max(shown, {}, &std::pair<Ms, Ms>::second).second;
    for (const Track& track : document.tracks) {
      if (is_audio(track) && !is_muted(track)) {
        for (const Clip& clip : *clips_of(track)) {
          const Ms end = end_ms(clip);
          if (end <= last || is_silent(clip) || is_disabled(clip) || fades_of(clip).out == 0)
            continue;
          issues.push_back({.rule = "fade_past_video",
                            .item_id = clip.id,
                            .start_ms = std::max(clip.timeline_start_ms, last),
                            .end_ms = end,
                            .message = "The sound of clip " + clip.id + " fades out at " +
                                       number(end) + " ms, but the last picture is at " +
                                       number(last) + " ms. End the clip there with trim_clip.",
                            .key = clip.id});
        }
      }
      const std::vector<TextItem>* items = items_of(track);
      if (!items || is_hidden(track)) continue;
      const auto check_end = [&](const char* kind, const auto& item) {
        if (end_ms(item) <= last) return;
        issues.push_back({.rule = "text_past_video",
                          .item_id = item.id,
                          .start_ms = std::max(item.timeline_start_ms, last),
                          .end_ms = end_ms(item),
                          .message = kind + (" " + item.id) + " ends at " + number(end_ms(item)) +
                                     " ms, after the last picture at " + number(last) + " ms.",
                          .key = item.id});
      };
      for (const TextItem& item : *items) check_end("Text", item);
      for (const ShapeItem& shape : shapes_of(track)) check_end("Shape", shape);
    }
  }
  std::ranges::stable_sort(issues, {}, &EditIssue::start_ms);
  return issues;
}

std::vector<EditIssue> new_issues(const std::vector<EditIssue>& before,
                                  const std::vector<EditIssue>& after, Ms one_frame) {
  using Groups = std::map<std::pair<std::string, std::string>, Pointers>;
  const auto group = [](const std::vector<EditIssue>& issues) {
    Groups groups;
    for (const EditIssue& issue : issues) groups[{issue.rule, issue.key}].push_back(&issue);
    return groups;
  };
  Groups old = group(before);
  std::set<const EditIssue*> fresh;
  for (auto& [name, found] : group(after)) {
    const std::string& rule = name.first;
    const Pointers& known = old[name];
    if (rule == "no_picture") {
      Ms growth = 0;
      for (const EditIssue* issue : found) growth += length(*issue);
      for (const EditIssue* issue : known) growth -= length(*issue);
      if (growth < one_frame) continue;
      std::multiset<Ms> lengths;
      for (const EditIssue* issue : known) lengths.insert(length(*issue));
      for (const EditIssue* issue : found) {
        const auto same = lengths.find(length(*issue));
        if (same == lengths.end()) {
          fresh.insert(issue);
        } else {
          lengths.erase(same);
        }
      }
    } else if (rule == "text_past_video" || rule == "fade_past_video") {
      const EditIssue* issue = found.front();  // an id is there once
      if (known.empty() || length(*issue) - length(*known.front()) >= one_frame) {
        fresh.insert(issue);
      }
    } else {
      add_surplus(known, found, fresh);
    }
  }
  std::vector<EditIssue> result;
  for (const EditIssue& issue : after) {
    if (fresh.contains(&issue)) result.push_back(issue);
  }
  return result;
}

}  // namespace editor
