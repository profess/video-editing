#include "agent/tools/loudness_tools.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "agent/tools/cut_ranges.hpp"
#include "agent/tools/planned_edit_tool.hpp"
#include "document/animation.hpp"
#include "document/properties.hpp"
#include "document/sound_effects.hpp"
#include "footage/mix_loudness.hpp"

namespace editor {
namespace {

using rfl::DefaultVal;
using rfl::Description;
using rfl::Generic;

constexpr const char* kLevelClips = "level_clips";
constexpr int kLoudest = 400;  // percent

using Lufs = IntBetween<-40, -5>;

struct LevelClipsParams {
  Description<"Ids of the clips. Default: all clips with speech on the main track.",
              std::optional<std::vector<std::string>>>
      clip_ids;
  Description<"Instead of clip_ids: all clips of this track.", std::optional<std::string>> track_id;
  using Target = Description<"How loud each of them gets, in LUFS.", Lufs>;
  DefaultVal<Target> target_lufs = Target(Lufs(kSpeechLufs));

  void check(const std::string& op) const {
    if (clip_ids.value() && track_id.value()) {
      throw OperationError(op, "params_invalid", "give clip_ids or track_id, not both");
    }
  }
};

struct SetLoudnessParams {
  using Target =
      Description<"-14 for the internet, -16 for podcasts, -23 for television (LUFS).", Lufs>;
  DefaultVal<Target> target_lufs = Target(Lufs(kVideoLufs));
};

/// "c1, c2 and 5 more"
std::string listed(const std::vector<std::string>& ids) {
  constexpr std::size_t kMost = 10;
  std::string text;
  for (std::size_t i = 0; i < std::min(ids.size(), kMost); ++i) {
    text += (i == 0 ? "" : ", ") + ids[i];
  }
  if (ids.size() > kMost) text += " and " + std::to_string(ids.size() - kMost) + " more";
  return text;
}

std::string in_lufs(double lufs) {
  const long long tenths = std::llround(std::abs(lufs) * 10);
  return (lufs < 0 && tenths > 0 ? "-" : "") + std::to_string(tenths / 10) + "." +
         std::to_string(tenths % 10) + " LUFS";
}

/// Several notes in one field.
class Notes {
 public:
  void add(const std::string& note) { text_ += (text_.empty() ? "" : "; ") + note; }
  void write(Generic::Object& notes) const {
    if (!text_.empty()) notes["note"] = Generic(text_);
  }

 private:
  std::string text_;
};

constexpr const char* kLessExact =
    "sound effects, channels, pan and ducking don't count in the calculation, so the result can "
    "be 2 LU or more off";

bool changes_loudness(const Clip& clip) {
  return std::ranges::any_of(sound_effects_of(clip),
                             [](const SoundEffect& effect) { return !does_nothing(effect); }) ||
         clip.channels.value() || clip.pan_percent.value();
}

struct Found {
  const Track* track;
  const Clip* clip;
};

std::vector<Found> clips_by_id(const ProjectDocument& document,
                               const std::vector<std::string>& ids) {
  std::vector<Found> found;
  for (std::size_t i = 0; i < ids.size(); ++i) {
    const std::size_t before = found.size();
    for (const Track& track : document.tracks) {
      const std::vector<Clip>* clips = clips_of(track);
      if (!clips) continue;
      const auto clip = std::ranges::find(*clips, ids[i], &Clip::id);
      if (clip != clips->end()) found.push_back({&track, &*clip});
    }
    if (found.size() == before) {
      throw OperationError(kLevelClips, "clip_not_found", "no clip with id " + ids[i],
                           "clip_ids." + std::to_string(i));
    }
  }
  return found;
}

PlannedEdit level(const std::vector<Found>& clips, const FootageIndexes& indexes, int target,
                  PlannedEdit edit) {
  edit.made = "loudness";
  edit.details["target_lufs"] = Generic(target);
  Notes notes;
  if (const auto there = edit.notes.get("note")) notes.add(there->to_string().value_or(""));
  std::vector<std::string> missing;
  for (const Found& entry : clips) {
    const auto index = indexes.find(entry.clip->asset_id);
    const auto* layer = index == indexes.end() ? nullptr : &index->second.layers.loudness;
    const bool known =
        layer && (ready(*layer) || (*layer && (*layer)->status == LayerStatus::skipped));
    if (known || !is_heard(*entry.track, *entry.clip)) continue;
    const std::string name = index == indexes.end() ? entry.clip->asset_id : index->second.filename;
    if (std::ranges::find(missing, name) == missing.end()) missing.push_back(name);
  }
  if (!missing.empty()) {
    notes.add("nothing was changed: the loudness of these files isn't measured yet: " +
              listed(missing));
    notes.write(edit.notes);
    return edit;
  }
  std::vector<std::string> silent;
  std::vector<std::string> animated;
  std::vector<std::string> limited;
  double quietest = 0;
  bool less_exact = false;
  std::int64_t count = 0;
  for (const auto& [track, clip] : clips) {
    if (keyframes_of(*clip, "volume_percent")) {
      animated.push_back(clip->id);
      continue;
    }
    const auto index = indexes.find(clip->asset_id);
    const LoudnessData* data =
        index == indexes.end() ? nullptr : ready(index->second.layers.loudness);
    const std::optional<int> loudness =
        data && !is_silent(*clip) && !is_disabled(*clip)
            ? loudness_of(*data, clip->source_in_ms, clip->source_out_ms)
            : std::nullopt;
    if (!loudness) {
      silent.push_back(clip->id);
      continue;
    }
    ++count;
    less_exact = less_exact || changes_loudness(*clip);
    const double wanted = 100 * std::pow(10, (target - *loudness / 10.0) / 20);
    if (std::lround(wanted) > kLoudest) {
      const double reached = *loudness / 10.0 + 20 * std::log10(kLoudest / 100.0);
      quietest = limited.empty() ? reached : std::min(quietest, reached);
      limited.push_back(clip->id);
    }
    const auto volume = std::clamp<std::int64_t>(std::lround(wanted), 1, kLoudest);
    if (volume == volume_percent(*clip)) continue;
    Generic::Array ids;
    ids.emplace_back(clip->id);
    edit.requests.push_back(
        request("set_clip_properties", {{"clip_ids", ids}, {"volume_percent", volume}}));
  }
  edit.count = count;
  if (!animated.empty()) notes.add("left out, their volume is animated: " + listed(animated));
  if (!silent.empty()) notes.add("left out, nothing is heard of them: " + listed(silent));
  if (!limited.empty()) {
    notes.add("400 % isn't enough for " + listed(limited) + ": the quietest gets " +
              in_lufs(quietest));
  }
  if (less_exact) notes.add(kLessExact);
  if (count > 0 && edit.requests.empty()) notes.add("these clips have this loudness already");
  notes.write(edit.notes);
  return edit;
}

/// The clips of a track in which something is said.
std::vector<Found> with_speech(const Track& track, const TimelineFootage& footage) {
  const std::vector<Word> words = footage.words();
  std::vector<Found> found;
  for (const Clip& clip : *clips_of(track)) {
    const bool speech = std::ranges::any_of(words, [&](const Word& word) {
      return word.start_ms >= clip.timeline_start_ms && word.end_ms <= end_ms(clip);
    });
    if (speech) found.push_back({&track, &clip});
  }
  return found;
}

PlannedEdit level_speech(const ProjectDocument& document, const FootageIndexes& indexes,
                         int target) {
  const Track& main = main_track(document);
  const TimelineFootage footage = map_to_timeline(main, indexes);
  PlannedEdit edit;
  note_transcript(footage, edit.notes);
  return level(with_speech(main, footage), indexes, target, std::move(edit));
}

}  // namespace

std::optional<int> loudness_now(const ProjectDocument& document, const FootageIndexes& indexes) {
  if (!without_loudness(document, indexes).empty()) return std::nullopt;
  return mix_loudness(document, indexes);
}

PlannedEdit plan_levels(const ProjectDocument& document, const FootageIndexes& indexes,
                        const std::vector<std::string>& clip_ids, int target_lufs) {
  if (clip_ids.empty()) return level_speech(document, indexes, target_lufs);
  return level(clips_by_id(document, clip_ids), indexes, target_lufs, {});
}

PlannedEdit plan_loudness(const ProjectDocument& document, const FootageIndexes& indexes,
                          int target_lufs) {
  PlannedEdit edit{.made = "loudness", .count = std::nullopt};
  edit.details["target_lufs"] = Generic(target_lufs);
  Notes notes;
  if (const auto missing = without_loudness(document, indexes); !missing.empty()) {
    notes.add("nothing was changed: the loudness of these files isn't measured yet: " +
              listed(missing));
    notes.write(edit.notes);
    return edit;
  }
  const std::optional<int> now = mix_loudness(document, indexes);
  if (!now) {
    notes.add("nothing was changed: nothing is heard in this project");
    notes.write(edit.notes);
    return edit;
  }
  const int master = master_volume_percent(document);
  const double wanted = master * std::pow(10, (target_lufs - *now / 10.0) / 20);
  const auto volume = std::clamp<std::int64_t>(std::lround(wanted), 1, kLoudest);
  edit.details["before_lufs"] = Generic(*now / 10.0);
  edit.details["volume_percent"] = Generic(volume);
  if (std::lround(wanted) > kLoudest) {
    notes.add("400 % isn't enough: the video gets " +
              in_lufs(*now / 10.0 + 20 * std::log10(static_cast<double>(kLoudest) / master)));
  }
  const bool less_exact = std::ranges::any_of(document.tracks, [](const Track& track) {
    const TrackSound sound = sound_of(track);
    const std::vector<Clip>* clips = clips_of(track);
    return sound.duck_percent > 0 || sound.pan_percent != 0 ||
           (clips && std::ranges::any_of(*clips, [&](const Clip& clip) {
              return is_heard(track, clip) && changes_loudness(clip);
            }));
  });
  if (less_exact) notes.add(kLessExact);
  if (volume == master) {
    notes.add("the video has this loudness already");
  } else {
    edit.requests.push_back(request("set_master_volume", {{"volume_percent", volume}}));
  }
  notes.write(edit.notes);
  return edit;
}

PlannedEditTool level_clips_tool() {
  return planned_tool<LevelClipsParams>(
      kLevelClips,
      "Make clips equally loud, in one step: sets the volume of each from its measured loudness, "
      "whatever it is now. Use it instead of working out volumes yourself.",
      [](const ProjectDocument& document, const LevelClipsParams& p,
         const FootageIndexes& indexes) {
        const int target = raw(p.target_lufs);
        if (const auto& ids = p.clip_ids.value(); ids && !ids->empty()) {
          return plan_levels(document, indexes, *ids, target);
        }
        if (!p.track_id.value()) return level_speech(document, indexes, target);
        const Track& track = inspect_track(document, kLevelClips, p.track_id.value());
        std::vector<Found> clips;
        for (const Clip& clip : *clips_of(track)) clips.push_back({&track, &clip});
        return level(clips, indexes, target, {});
      });
}

PlannedEditTool set_loudness_tool() {
  return planned_tool<SetLoudnessParams>(
      "set_loudness",
      "Bring the whole video to a loudness, in one step: sets its volume from the measured "
      "loudness of everything that is heard. Call it last.",
      [](const ProjectDocument& document, const SetLoudnessParams& p,
         const FootageIndexes& indexes) {
        return plan_loudness(document, indexes, raw(p.target_lufs));
      });
}

}  // namespace editor
