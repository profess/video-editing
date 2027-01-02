#include "agent/tools/face_tools.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

#include "agent/tools/face_areas.hpp"
#include "agent/tools/notes.hpp"
#include "agent/tools/perception_specs.hpp"
#include "agent/tools/planned_edit_tool.hpp"
#include "document/animation.hpp"
#include "document/canvas.hpp"
#include "document/effects.hpp"
#include "document/made_needs.hpp"
#include "document/masks.hpp"
#include "document/processing.hpp"
#include "document/properties.hpp"
#include "document/shown_picture.hpp"
#include "document/time_map.hpp"
#include "footage/search.hpp"

namespace editor {
namespace {

using rfl::DefaultVal;
using rfl::Description;
using rfl::Generic;
using Array = rfl::Generic::Array;
using Object = rfl::Generic::Object;

constexpr const char* kBlurFaces = "blur_faces";
constexpr const char* kFollowFace = "follow_face";
constexpr const char* kListFaces = "list_faces";
constexpr const char* kPleaseCheck =
    "faces that are turned away or far off may be missed; please check";

// --- Clips and the faces in them ---

struct Found {
  const Track* track = nullptr;
  std::size_t place = 0;

  const std::vector<Clip>& clips() const { return *clips_of(*track); }
  const Clip& clip() const { return clips()[place]; }
};

Found find(const ProjectDocument& document, const std::string& op, const std::string& id,
           const std::string& field) {
  for (const Track& track : document.tracks) {
    const std::vector<Clip>* clips = clips_of(track);
    if (!clips) continue;
    const auto clip = std::ranges::find(*clips, id, &Clip::id);
    if (clip == clips->end()) continue;
    if (is_audio(track)) {
      throw OperationError(op, "track_kind_mismatch",
                           "clip " + id + " is on an audio track and has no picture", field);
    }
    return {.track = &track, .place = static_cast<std::size_t>(clip - clips->begin())};
  }
  throw OperationError(op, "clip_not_found", "no clip with id " + id, field);
}

/// Why nothing is known about the faces of a file; empty if something is. For the model.
std::string why_unknown(const FootageIndexes& indexes, const std::string& asset_id) {
  const auto index = indexes.find(asset_id);
  if (index == indexes.end()) return "not searched for faces yet";
  const auto& layer = index->second.layers.faces;
  if (ready(layer)) return "";
  if (is_pending(layer)) {
    return index->second.faces_off
               ? "not searched for faces, because finding faces is turned off in the "
                 "settings"
               : "not searched for faces yet, this is still running";
  }
  if (layer->status == LayerStatus::skipped) return "photos aren't searched for faces";
  return "looking for faces failed";
}

/// Only for files for which `why_unknown` is empty.
const FacesData& faces_of(const FootageIndexes& indexes, const Clip& clip) {
  return *ready(indexes.at(clip.asset_id).layers.faces);
}

/// The source time that a clip shows, also while it comes in and goes out.
Seen shown_source(const Found& found, const AssetInfo& asset, Ms one_frame) {
  const Clip& clip = found.clip();
  Beyond more = beyond(found.clips(), found.place, one_frame);
  if (has_time_map(clip)) {
    // Backwards and at a freeze the picture can be the one before its time.
    const Ms picture = 1000 * asset.fps_den / asset.fps_num + 1;
    more = {.before = more.before + picture, .after = more.after + picture};
  }
  return {.from_ms = std::max<Ms>(clip.source_in_ms - more.before, 0),
          .to_ms = std::min(clip.source_out_ms + more.after, asset.duration_ms)};
}

std::vector<const Face*> faces_seen(const FacesData& data, const Seen& shown, Ms duration_ms) {
  std::vector<const Face*> result;
  for (const Face& face : data.faces) {
    const Seen when = seen(face, data.cuts, duration_ms);
    if (when.from_ms < shown.to_ms && when.to_ms > shown.from_ms) result.push_back(&face);
  }
  return result;
}

const Effect* faces_effect(const Clip& clip) {
  const std::vector<Effect>& effects = effects_of(clip);
  const auto found =
      std::ranges::find_if(effects, [](const Effect& effect) { return is_searched(effect); });
  return found == effects.end() ? nullptr : &*found;
}

/// Whether the mask covers the face. The document doesn't know faces, so this is worked out. Where
/// nobody had looked everything was blurred, and so was a face that is only there.
bool is_covered(const Face& face, const Mask& mask) {
  std::size_t known = 0;
  std::size_t covered = 0;
  for (const FaceBox& box : face.boxes) {
    const auto at = static_cast<double>(box.at_ms);
    if (!is_known_at(mask, at)) continue;
    ++known;
    const bool inside = std::ranges::any_of(mask.areas, [&](const MaskArea& area) {
      const AreaAt place = area_at(area, at);
      if (place.width <= 0 || place.height <= 0) return false;
      return std::hypot((box.x - place.x) / (place.width / 2),
                        (box.y - place.y) / (place.height / 2)) <= 1;
    });
    if (inside) ++covered;
  }
  return 2 * covered >= known;
}

void check_face_ids(const std::string& op, const FacesData& data, const std::vector<int>& ids) {
  for (const int id : ids) {
    if (std::ranges::find(data.faces, id, &Face::id) != data.faces.end()) continue;
    throw OperationError(op, "params_invalid",
                         "the file has no face " + std::to_string(id) + "; see list_faces",
                         op == kBlurFaces ? "faces" : "face");
  }
}

// --- blur_faces ---

/// The height of the largest of these faces at these times.
int largest_height(const std::vector<const Face*>& faces, const SearchedRange& range) {
  int result = 0;
  for (const Face* face : faces) {
    for (const FaceBox& box : face->boxes) {
      if (box.at_ms < range.start_ms - kFaceStepMs || box.at_ms > range.end_ms + kFaceStepMs)
        continue;
      result = std::max(result, box.height);
    }
  }
  return result;
}

/// The strength at which a face of this height isn't recognised any more. A blur goes by the
/// picture's size, so a face that fills it needs more. Over 100 no strength is enough.
int hiding(int height) { return std::max(height / 5, kFaceBlurPercent); }

Generic in_percent(int thousandths) { return Generic(thousandths / 10.0); }

Generic mask_params(const Mask& mask) {
  Array areas;
  for (const MaskArea& area : mask.areas) {
    Array places;
    for (const AreaPlace& place : area.places) {
      places.emplace_back(object({{"at_ms", place.at_ms},
                                  {"x_percent", in_percent(place.x)},
                                  {"y_percent", in_percent(place.y)},
                                  {"width_percent", in_percent(place.width)},
                                  {"height_percent", in_percent(place.height)}}));
    }
    areas.emplace_back(object({{"shape", area.shape.name()}, {"places", places}}));
  }
  const SearchedRange& range = *mask.searched.value();
  Object params;
  params["areas"] = Generic(areas);
  params["searched"] = object({{"start_ms", range.start_ms}, {"end_ms", range.end_ms}});
  if (const int feather = feather_percent(mask)) params["feather_percent"] = Generic(feather);
  return Generic(params);
}

/// All effects of the clip but one, as `set_effects` takes them, each with its place.
Array other_effects(const Clip& clip, const Effect* without) {
  Array entries;
  const std::vector<Effect>& effects = effects_of(clip);
  for (std::size_t i = 0; i < effects.size(); ++i) {
    const Effect& effect = effects[i];
    if (&effect == without) continue;
    Object entry;
    entry["type"] = Generic(effect.type.name());
    entry["was"] = Generic(static_cast<std::int64_t>(i));
    entry["enabled"] = Generic(is_enabled(effect));
    for (const EffectSetting& setting : effect_settings()) {
      if (const auto value = setting.given(effect)) entry[setting.name] = Generic(*value);
    }
    entries.emplace_back(entry);
  }
  return entries;
}

OperationRequest replace_effects(const Clip& clip, Array effects) {
  return request("set_effects", {{"clip_ids", Array{Generic(clip.id)}},
                                 {"effects", std::move(effects)},
                                 {"mode", "replace"}});
}

class FaceBlur {
 public:
  FaceBlur(const ProjectDocument& document, const FootageIndexes& indexes,
           const std::vector<AssetInfo>& assets, const BlurFaces& wanted)
      : document_(document), indexes_(indexes), assets_(assets), wanted_(wanted) {}

  PlannedEdit plan() {
    edit_.made = "faces";
    std::vector<Found> clips;
    for (std::size_t i = 0; i < wanted_.clip_ids.size(); ++i) {
      clips.push_back(
          find(document_, kBlurFaces, wanted_.clip_ids[i], "clip_ids." + std::to_string(i)));
    }
    if (wanted_.remove) {
      for (const Found& found : clips) remove(found.clip());
    } else {
      if (wanted_.faces) check_faces(clips);
      for (const Found& found : clips) blur(found);
    }
    describe();
    return std::move(edit_);
  }

 private:
  /// Ids are those of one file.
  void check_faces(const std::vector<Found>& clips) const {
    for (const Found& found : clips) {
      if (found.clip().asset_id == clips.front().clip().asset_id) continue;
      throw OperationError(kBlurFaces, "params_invalid",
                           "faces is only for clips of one file, because every file counts its own "
                           "faces",
                           "faces");
    }
    if (clips.empty() || !why_unknown(indexes_, clips.front().clip().asset_id).empty()) return;
    check_face_ids(kBlurFaces, faces_of(indexes_, clips.front().clip()), *wanted_.faces);
  }

  void remove(const Clip& clip) {
    const Effect* present = faces_effect(clip);
    if (!present) return;
    edit_.requests.push_back(replace_effects(clip, other_effects(clip, present)));
    ++removed_;
  }

  void blur(const Found& found) {
    const Clip& clip = found.clip();
    const AssetInfo* asset = find_asset(assets_, clip.asset_id);
    const std::string unknown = why_unknown(indexes_, clip.asset_id);
    if (!asset || !unknown.empty()) {
      add_once(unknown_, (asset ? asset->original_filename : clip.asset_id) + ": " +
                             (unknown.empty() ? "missing" : unknown));
      return;
    }
    const FacesData& data = faces_of(indexes_, clip);
    const Ms one_frame = min_duration_ms(document_);
    const Seen shown = shown_source(found, *asset, one_frame);
    const std::vector<const Face*> there = faces_seen(data, shown, asset->duration_ms);
    if (there.empty()) {
      ++without_faces_;
      remove(clip);
      return;
    }
    if (stabilise_percent(clip) > 0) {
      stabilised_.push_back(clip.id);
      return;
    }
    const Effect* present = faces_effect(clip);
    const std::optional<std::vector<const Face*>> faces = chosen(data, there, present);
    if (!faces) {
      not_in_clip_.push_back(clip.id);
      return;
    }
    if (!present && effects_of(clip).size() >= kMaxEffects) {
      full_.push_back(clip.id);
      return;
    }
    const auto covered = cover_faces(*faces, data.cuts, shown,
                                     {.rate = {asset->fps_num, asset->fps_den},
                                      .duration_ms = asset->duration_ms,
                                      // A frame more or less doesn't matter.
                                      .frame_ms = (one_frame + 1) * fastest_speed(clip) / 100 + 1});
    if (!covered) {
      too_many_places_.push_back(clip.id);
      return;
    }
    add_requests(clip, present, *covered, hiding(largest_height(*faces, covered->searched)));
    ++count_;
    for (const Face* face : there) {
      if (std::ranges::find(*faces, face) == faces->end()) ++still_seen_;
      if (std::ranges::find(covered->left_out, face->id) != covered->left_out.end()) ++crowded_out_;
    }
  }

  /// Nothing if none of the faces that were asked for is in the clip.
  std::optional<std::vector<const Face*>> chosen(const FacesData& data,
                                                 const std::vector<const Face*>& there,
                                                 const Effect* present) const {
    std::vector<const Face*> faces;
    const auto is_wanted = [&](const Face& face) {
      return !wanted_.faces || std::ranges::find(*wanted_.faces, face.id) != wanted_.faces->end();
    };
    if (std::ranges::none_of(there, [&](const Face* face) { return is_wanted(*face); })) {
      return std::nullopt;
    }
    for (const Face& face : data.faces) {
      if (is_wanted(face) || (present && is_covered(face, *present->mask.value()))) {
        faces.push_back(&face);
      }
    }
    return faces;
  }

  void add_requests(const Clip& clip, const Effect* present, const FaceAreas& covered,
                    int strong_enough) {
    const std::vector<Effect>& effects = effects_of(clip);
    const std::string type = wanted_.effect.value_or(present ? present->type.name() : "blur");
    const bool animated = present && is_amount_animated(*present);
    const auto before =
        present && !animated ? std::optional(amount_of(*present)) : std::optional<int>();
    std::optional<int> amount = wanted_.amount_percent;
    if (!amount && !animated) amount = before.value_or(std::min(strong_enough, 100));
    if (amount && *amount < strong_enough) too_weak_.push_back(clip.id);
    if (animated && amount) {
      edit_.requests.push_back(
          request("set_keyframes", {{"item_id", clip.id},
                                    {"property", "effect_amount"},
                                    {"effect", present->type.name()},
                                    {"effect_index", place_of(effects, present)},
                                    {"keyframes", Array()},
                                    {"mode", "replace"}}));
      ended_animation_ = true;
    }
    // First in the list: later a mirror or a wave has moved the picture, and the face isn't where
    // the mask is.
    const bool right = present && present == effects.data() && is_enabled(*present) &&
                       present->type.name() == type && !(animated && amount) && amount == before;
    if (!right) {
      Object entry;
      entry["type"] = Generic(type);
      entry["enabled"] = Generic(true);
      if (amount) entry["amount_percent"] = Generic(*amount);
      if (present) entry["was"] = Generic(place_of(effects, present));
      Array all = {Generic(entry)};
      std::ranges::move(other_effects(clip, present), std::back_inserter(all));
      edit_.requests.push_back(replace_effects(clip, std::move(all)));
    }
    Mask mask{.areas = covered.areas};
    mask.searched = std::optional(covered.searched);
    if (present) mask.feather_percent = present->mask.value()->feather_percent;
    mask = normal(std::move(mask));
    if (present && same_masks(present->mask.value(), mask)) return;
    edit_.requests.push_back(request("set_mask", {{"clip_ids", Array{Generic(clip.id)}},
                                                  {"effect", type},
                                                  {"effect_index", 0},
                                                  {"mask", mask_params(mask)}}));
  }

  static std::int64_t place_of(const std::vector<Effect>& effects, const Effect* effect) {
    return effect - effects.data();
  }
  /// Of an effect whose amount doesn't change.
  static int amount_of(const Effect& effect) {
    return static_cast<int>(std::lround(values_of(effect, 0).amount));
  }
  static void add_once(std::vector<std::string>& list, std::string text) {
    if (std::ranges::find(list, text) == list.end()) list.push_back(std::move(text));
  }

  void describe() {
    edit_.count = count_;
    if (wanted_.remove) {
      edit_.count = removed_;
      edit_.details["removed"] = Generic(true);
      if (removed_ == 0) notes_.add("these clips have no blurred faces");
      notes_.write(edit_.notes);
      return;
    }
    if (without_faces_ > 0) {
      edit_.details["clips_without_faces"] = Generic(without_faces_);
      notes_.add("no face was found in " + std::to_string(without_faces_) +
                 (without_faces_ == 1 ? " clip" : " clips") +
                 (removed_ > 0 ? "; the old blur was taken off " + std::to_string(removed_) : ""));
    }
    for (const std::string& file : unknown_) notes_.add(file);
    if (!stabilised_.empty()) {
      const bool one = stabilised_.size() == 1;
      notes_.add(listed(stabilised_) + (one ? " is stabilised, its" : " are stabilised, their") +
                 " faces can still be seen");
    }
    if (!not_in_clip_.empty()) {
      notes_.add("these faces aren't in " + listed(not_in_clip_) + ", which stays as it is");
    }
    if (!full_.empty()) {
      notes_.add("nothing was changed in " + listed(full_) + ": 8 effects are there already");
    }
    if (!too_many_places_.empty()) {
      notes_.add("nothing was changed in " + listed(too_many_places_) +
                 ": the faces move too much for one clip; split it");
    }
    if (crowded_out_ > 0) {
      notes_.add("more than 8 faces at once: " + std::to_string(crowded_out_) +
                 (crowded_out_ == 1 ? " smaller one" : " smaller ones") + " can still be seen");
    }
    if (still_seen_ > 0) {
      notes_.add(std::to_string(still_seen_) + (still_seen_ == 1 ? " other face" : " other faces") +
                 " can still be seen");
    }
    if (!too_weak_.empty()) {
      notes_.add("in " + listed(too_weak_) +
                 " a face is so large that it may still be recognised at this strength; stronger "
                 "or pixelate hides more");
    }
    if (ended_animation_) {
      notes_.add("the changing strength was replaced by " +
                 std::to_string(wanted_.amount_percent.value_or(0)));
    }
    if (wanted_.clip_ids.empty()) notes_.add("there are no clips");
    if (count_ > 0 && edit_.requests.empty()) notes_.add("these faces are blurred already");
    if (count_ > 0) notes_.add(kPleaseCheck);
    notes_.write(edit_.notes);
  }

  const ProjectDocument& document_;
  const FootageIndexes& indexes_;
  const std::vector<AssetInfo>& assets_;
  const BlurFaces& wanted_;
  PlannedEdit edit_;
  Notes notes_;
  std::int64_t count_ = 0;
  std::int64_t removed_ = 0;
  std::int64_t without_faces_ = 0;
  std::int64_t still_seen_ = 0;
  std::int64_t crowded_out_ = 0;
  bool ended_animation_ = false;
  std::vector<std::string> unknown_;
  std::vector<std::string> stabilised_;
  std::vector<std::string> too_weak_;
  std::vector<std::string> not_in_clip_;
  std::vector<std::string> full_;
  std::vector<std::string> too_many_places_;
};

// --- follow_face ---

/// Where the picture is at a moment, in percent of the canvas from its middle.
struct Position {
  Ms at_ms = 0;
  int x = 0;
  int y = 0;
};

/// The middle of a face, from 0 to 1 of the picture as it is shown.
struct Middle {
  Ms at_ms = 0;
  double x = 0.5;
  double y = 0.5;
};

/// A part of a clip without a cut, in timeline time.
struct ShotPart {
  Ms start_ms = 0;
  Ms end_ms = 0;
  std::vector<Middle> middles;  // empty without a face
};

/// The parts of a clip between the cuts of its file, in the order in which they are shown, for a
/// clip that runs in one direction. A part begins half a frame before the first frame that shows
/// it, so that neither rounding nor the clip's place between two frames puts the change into the
/// wrong one.
std::vector<std::pair<std::size_t, ShotPart>> shots_of(const Clip& clip,
                                                       const std::vector<Ms>& cuts,
                                                       const Rate& rate, int fps) {
  std::vector<std::int64_t> firsts;  // the first picture of every shot but the first
  for (const Ms cut : cuts) firsts.push_back(picture_of_cut(cut, rate));
  const auto shot_at = [&](std::int64_t frame) {
    return static_cast<std::size_t>(
        std::ranges::upper_bound(firsts, picture_after(clip, frame, fps, rate)) - firsts.begin());
  };
  const std::int64_t frames = frames_of(clip, fps);
  const Ms end = end_ms(clip);
  std::vector<std::pair<std::size_t, ShotPart>> shots = {
      {shot_at(0), {.start_ms = clip.timeline_start_ms, .end_ms = end}}};
  std::int64_t first = 0;
  while (true) {
    const std::size_t shot = shots.back().first;
    std::int64_t least = first + 1;
    std::int64_t most = frames;
    while (least < most) {  // the first frame that shows another shot
      const std::int64_t middle = (least + most) / 2;
      if (shot_at(middle) != shot) {
        most = middle;
      } else {
        least = middle + 1;
      }
    }
    if (least >= frames) return shots;
    first = least;
    const Ms at = clip.timeline_start_ms + divide((2 * first - 1) * 500, fps);
    shots.back().second.end_ms = at;
    shots.push_back({shot_at(first), {.start_ms = at, .end_ms = end}});
  }
}

/// A clip that runs backwards can't hold a value until it jumps, so at a change of the shot it
/// gets two keyframes: between two frames, as far as the file's milliseconds tell them apart.
std::pair<Ms, Ms> around_change(const Clip& clip, Ms at, int fps) {
  for (const Ms apart : {1000 / fps / 4, 1000 / fps / 2, 1000 / fps, 2000 / fps}) {
    if (source_at(clip, at - apart) != source_at(clip, at + apart)) return {at - apart, at + apart};
  }
  return {at - 4000 / fps, std::min(at + 4000 / fps, end_ms(clip))};
}

std::size_t shot_of(const Face& face, const std::vector<Ms>& cuts) {
  return static_cast<std::size_t>(std::ranges::upper_bound(cuts, face.boxes.front().at_ms) -
                                  cuts.begin());
}

/// The face that is large for the longest time between two source times. Null if none is there.
const Face* main_face(const FacesData& data, std::size_t shot, Ms from, Ms to,
                      const std::optional<int>& wanted) {
  const Face* best = nullptr;
  double most = 0;
  for (const Face& face : data.faces) {
    if (shot_of(face, data.cuts) != shot) continue;
    double weight = 0;
    for (const FaceBox& box : face.boxes) {
      if (box.at_ms < from - kAroundFace || box.at_ms > to + kAroundFace) continue;
      weight += static_cast<double>(box.width) * box.height;
    }
    if (weight > 0 && wanted == face.id) return &face;
    if (weight > most) {
      best = &face;
      most = weight;
    }
  }
  return best;
}

/// The mean place of a face over a time, or the nearest if it isn't there.
Middle middle_of(const Face& face, Ms from, Ms at, Ms to, const Clip& clip) {
  double x = 0;
  double y = 0;
  int count = 0;
  for (const FaceBox& box : face.boxes) {
    if (box.at_ms < from || box.at_ms > to) continue;
    x += box.x;
    y += box.y;
    ++count;
  }
  if (count == 0) {
    const FaceBox& near = *std::ranges::min_element(
        face.boxes, {}, [&](const FaceBox& box) { return std::abs(box.at_ms - at); });
    x = near.x;
    y = near.y;
    count = 1;
  }
  x /= count * 1000.0;
  y /= count * 1000.0;
  return {.x = is_flipped_x(clip) ? 1 - x : x, .y = is_flipped_y(clip) ? 1 - y : y};
}

/// How the clip's picture lies on the canvas, and how far it can be moved.
struct Framing {
  Framing(const AssetInfo& asset, const ProjectDocument& document)
      : canvas_width(static_cast<int>(raw(document.settings.width))),
        canvas_height(static_cast<int>(raw(document.settings.height))),
        fitted(contain_rect(asset.width, asset.height, canvas_width, canvas_height)),
        covering(std::max(rounded_up(100 * canvas_width, fitted.width),
                          rounded_up(100 * canvas_height, fitted.height))) {}

  static int rounded_up(int a, int b) { return (a + b - 1) / b; }

  void zoom(int percent) { scale = std::clamp(rounded_up(covering * percent, 100), 10, 1000); }

  /// The picture's size, as a part of the canvas.
  double across() const { return fitted.width * scale / 100.0 / canvas_width; }
  double down() const { return fitted.height * scale / 100.0 / canvas_height; }

  /// In percent of the canvas: further, and its edge would be seen.
  static int limit(double size) {
    return std::clamp(static_cast<int>(std::floor((size - 1) / 2 * 100 + 1e-9)), 0, 100);
  }

  /// The face in the middle and at two fifths of the height, as far as the picture reaches.
  Position position(const Middle& middle) const {
    const auto inside = [](double value, int most) {
      return std::clamp(static_cast<int>(std::lround(value)), -most, most);
    };
    return {.at_ms = middle.at_ms,
            .x = inside(-(middle.x - 0.5) * across() * 100, limit(across())),
            .y = inside(-10 - (middle.y - 0.5) * down() * 100, limit(down()))};
  }

  /// The largest zoom at which the picture need not be moved by more than the canvas is large.
  int largest_zoom(const std::vector<ShotPart>& shots) const {
    double most = 1000;
    const double wide = fitted.width * covering / 100.0 / canvas_width;
    const double high = fitted.height * covering / 100.0 / canvas_height;
    for (const ShotPart& shot : shots) {
      for (const Middle& middle : shot.middles) {
        if (const double x = std::abs(middle.x - 0.5) * wide; x > 0) most = std::min(most, 1 / x);
        // 0.1 + (y - 0.5) * high from -1 to 1.
        const double y = (middle.y - 0.5) * high;
        if (y > 0) most = std::min(most, 0.9 / y);
        if (y < 0) most = std::min(most, 1.1 / -y);
      }
    }
    return std::max(100, static_cast<int>(std::floor(most * 100 + 1e-9)));
  }

  int canvas_width;
  int canvas_height;
  Rect fitted;
  int covering;
  int scale = 100;
};

/// Without the places that are less than 2 percent off the straight line between the others.
std::vector<Position> fewer(const std::vector<Position>& all) {
  const auto off = [](const Position& position, double x, double y) {
    return std::max(std::abs(position.x - x), std::abs(position.y - y));
  };
  if (std::ranges::all_of(all, [&](const Position& position) {
        return off(position, all.front().x, all.front().y) < 2;
      })) {
    return {all.front()};
  }
  std::vector<Position> result;
  const auto distance = [&](std::size_t i, std::size_t a, std::size_t b) {
    const double t = static_cast<double>(all[i].at_ms - all[a].at_ms) /
                     static_cast<double>(all[b].at_ms - all[a].at_ms);
    const auto line = [&](int from, int to) { return from + (to - from) * t; };
    // Two whole percent are too far, so that is a little more than 1.
    return off(all[i], line(all[a].x, all[b].x), line(all[a].y, all[b].y)) / 2 + 1e-9;
  };
  for (const std::size_t i : needed(all.size(), distance)) result.push_back(all[i]);
  return result;
}

struct Keyframes {
  Array x;
  Array y;
  bool same_x = true;
  bool same_y = true;
  int first_x = 0;
  int first_y = 0;
};

/// `holds`: the last value of a shot stays until the next one begins.
Keyframes keyframes_for(const std::vector<std::vector<Position>>& shots, bool holds) {
  Keyframes result;
  result.first_x = shots.front().front().x;
  result.first_y = shots.front().front().y;
  for (const std::vector<Position>& shot : shots) {
    for (std::size_t i = 0; i < shot.size(); ++i) {
      const std::size_t left = shot.size() - 1 - i;
      const char* easing = left == 0             ? holds ? "hold" : "linear"
                           : i == 0 || left == 1 ? "ease_in_out"
                                                 : "linear";
      const Position& at = shot[i];
      const auto keyframe = [&](int value) {
        return object({{"at_ms", at.at_ms}, {"value", value}, {"easing", easing}});
      };
      result.x.push_back(keyframe(at.x));
      result.y.push_back(keyframe(at.y));
      result.same_x = result.same_x && at.x == result.first_x;
      result.same_y = result.same_y && at.y == result.first_y;
    }
  }
  return result;
}

// --- list_faces ---

struct ListFacesParams {
  TrackId track_id;
  Description<"Timeline start (ms). Default: 0.", std::optional<Time>> start_ms;
  Description<"Timeline end (ms). Default: the end of the project.", std::optional<Time>> end_ms;
};

PerceptionResult list_faces(const ProjectDocument& document, const ListFacesParams& p,
                            PerceptionContext& context) {
  constexpr std::size_t kMost = 50;
  const Track& track = inspect_track(document, kListFaces, p.track_id.value());
  if (!is_video(track)) {
    throw OperationError(kListFaces, "track_kind_mismatch", "select a video track", "track_id");
  }
  const Ms from = p.start_ms.value() ? p.start_ms.value()->value() : 0;
  const Ms to = p.end_ms.value() ? p.end_ms.value()->value() : duration_ms(document);
  struct Entry {
    Ms length = 0;
    Generic shown;
  };
  std::vector<Entry> entries;
  std::vector<std::string> unknown;
  for (const Clip& clip : *clips_of(track)) {
    if (is_disabled(clip) || end_ms(clip) <= from || clip.timeline_start_ms >= to) continue;
    const AssetInfo* asset = find_asset(context.assets, clip.asset_id);
    if (const std::string why = why_unknown(context.footage, clip.asset_id);
        !asset || !why.empty()) {
      const std::string text = (asset ? asset->original_filename : clip.asset_id) + ": " + why;
      if (std::ranges::find(unknown, text) == unknown.end()) unknown.push_back(text);
      continue;
    }
    const FacesData& data = faces_of(context.footage, clip);
    const Clip part =
        piece(clip, std::max(from, clip.timeline_start_ms), std::min(to, end_ms(clip)));
    const Ms first = part.source_in_ms;
    const Ms last = part.source_out_ms;
    const Effect* blur = faces_effect(clip);
    for (const Face* face : faces_seen(data, {first, last}, asset->duration_ms)) {
      const Seen when = seen(*face, data.cuts, asset->duration_ms);
      const auto shown_at = timeline_range(part, when.from_ms, when.to_ms);  // in a loop the first
      if (!shown_at) continue;
      const auto [start, end] = *shown_at;
      FaceBox sum;
      int count = 0;
      for (const FaceBox& box : face->boxes) {
        if (box.at_ms < first || box.at_ms > last) continue;
        sum.x += box.x;
        sum.y += box.y;
        sum.width += box.width;
        sum.height += box.height;
        ++count;
      }
      if (count == 0) {
        sum = *std::ranges::min_element(
            face->boxes, {}, [&](const FaceBox& box) { return std::abs(box.at_ms - first); });
        count = 1;
      }
      const auto mean = [&](int value) {
        return Generic(static_cast<std::int64_t>(std::lround(value / (count * 10.0))));
      };
      entries.push_back(
          {.length = end - start,
           .shown = object({{"face", face->id},
                            {"clip_id", clip.id},
                            {"start_ms", start},
                            {"end_ms", end},
                            {"x_percent", mean(sum.x)},
                            {"y_percent", mean(sum.y)},
                            {"width_percent", mean(sum.width)},
                            {"height_percent", mean(sum.height)},
                            {"blurred", blur && is_covered(*face, *blur->mask.value())}})});
    }
  }
  std::ranges::stable_sort(entries, std::ranges::greater(), &Entry::length);
  Array shown;
  for (std::size_t i = 0; i < std::min(entries.size(), kMost); ++i) {
    shown.push_back(std::move(entries[i].shown));
  }
  Object data;
  data["faces"] = Generic(shown);
  data["total"] = Generic(static_cast<std::int64_t>(entries.size()));
  if (!unknown.empty()) data["not_searched"] = Generic(to_array(unknown));
  return {Generic(data), {}};
}

// --- Params of the two edits ---

struct BlurFacesParams {
  Description<"Ids of the clips. Default: all clips of the main track.",
              std::optional<std::vector<std::string>>>
      clip_ids;
  Description<"Instead of clip_ids: all clips of this track.", std::optional<std::string>> track_id;
  Description<
      "Ids from list_faces, for certain persons only; then all clips must show the same file. They "
      "are added to those that are blurred already. To blur fewer: first remove, then again with "
      "faces. Default: all faces.",
      std::optional<rfl::Validator<std::vector<int>, rfl::Size<rfl::Minimum<1>>>>>
      faces;
  Description<"Default: as it is, or blur.", std::optional<rfl::Literal<"blur", "pixelate">>>
      effect;
  Description<"How strong. Default: as it is, or 60, and up to 100 for large faces.",
              std::optional<IntBetween<1, 100>>>
      amount_percent;
  Description<"true takes the blur off all faces of these clips. Not with other settings.",
              std::optional<bool>>
      remove;

  void check(const std::string& op) const {
    if (clip_ids.value() && track_id.value()) {
      throw OperationError(op, "params_invalid", "give clip_ids or track_id, not both");
    }
    if (remove.value().value_or(false) &&
        (faces.value() || effect.value() || amount_percent.value())) {
      throw OperationError(op, "params_invalid",
                           "remove takes only clip_ids or track_id; it is for all faces", "remove");
    }
  }
};

struct FollowFaceParams {
  Description<"Id of the clip; on a video track.", std::string> clip_id;
  Description<
      "Id from list_faces: who is followed in the shot that shows this face. In every other shot "
      "it is the largest face, and so it is by default.",
      std::optional<int>>
      face;
  using Zoom = Description<"100: as much of the picture as fits, without an empty edge.",
                           IntBetween<100, 300>>;
  DefaultVal<Zoom> zoom_percent = Zoom(IntBetween<100, 300>(100));
};

}  // namespace

PlannedEdit plan_blur_faces(const ProjectDocument& document, const FootageIndexes& indexes,
                            const std::vector<AssetInfo>& assets, const BlurFaces& wanted) {
  return FaceBlur(document, indexes, assets, wanted).plan();
}

PlannedEdit plan_follow_face(const ProjectDocument& document, const FootageIndexes& indexes,
                             const std::vector<AssetInfo>& assets, const FollowFace& wanted) {
  constexpr std::size_t kMostKeyframes = 64;
  constexpr Ms kMeanOver = 750;  // on both sides
  PlannedEdit edit{.made = "faces"};
  Notes notes;
  const auto nothing = [&](const std::string& why) {
    notes.add("nothing was changed: " + why);
    notes.write(edit.notes);
    return edit;
  };
  const Found found = find(document, kFollowFace, wanted.clip_id, "clip_id");
  const Clip& clip = found.clip();
  if (rotation_degrees(clip) != 0 || keyframes_of(clip, "rotation_degrees")) {
    throw OperationError(kFollowFace, "params_invalid",
                         "clip " + clip.id + " is rotated; a face can't be followed in it",
                         "clip_id");
  }
  const AssetInfo* asset = find_asset(assets, clip.asset_id);
  const std::string unknown = why_unknown(indexes, clip.asset_id);
  if (!asset || !unknown.empty()) {
    return nothing((asset ? asset->original_filename : clip.asset_id) + ": " + unknown);
  }
  const FacesData& data = faces_of(indexes, clip);
  if (wanted.face) check_face_ids(kFollowFace, data, {*wanted.face});

  const Direction runs = direction(clip);
  if (runs == Direction::mixed) {
    return nothing("clip " + clip.id +
                   " stands still, turns around or repeats, so it can't get keyframes");
  }
  const bool backwards = runs == Direction::backwards;
  const int fps = static_cast<int>(raw(document.settings.fps));
  const auto shots = shots_of(clip, data.cuts, {asset->fps_num, asset->fps_den}, fps);
  std::vector<const Face*> faces;
  for (const auto& [number, shot] : shots) {
    const auto [from, to] =
        std::minmax({source_at(clip, shot.start_ms), source_at(clip, shot.end_ms)});
    faces.push_back(main_face(data, number, from, to, wanted.face));
  }
  if (std::ranges::none_of(faces, [](const Face* face) { return face != nullptr; })) {
    return nothing("no face was found in clip " + clip.id);
  }
  if (wanted.face && std::ranges::none_of(faces, [&](const Face* face) {
        return face && face->id == *wanted.face;
      })) {
    return nothing("face " + std::to_string(*wanted.face) + " isn't in clip " + clip.id);
  }

  Framing framing(*asset, document);
  std::optional<Keyframes> keyframes;
  int zoom = wanted.zoom_percent;
  for (const Ms step : {500, 1000, 2000}) {
    std::vector<ShotPart> parts;
    for (std::size_t i = 0; i < shots.size(); ++i) {
      ShotPart part = shots[i].second;
      for (Ms at = part.start_ms; faces[i] && at < part.end_ms; at += step) {
        // Too near to the next shot's first keyframe, two times of the source could be the same.
        if (at > part.start_ms && part.end_ms - at < 100) break;
        const auto inside = [&](Ms t) {
          return source_at(clip, std::clamp(t, part.start_ms, part.end_ms));
        };
        const auto [from, to] = std::minmax({inside(at - kMeanOver), inside(at + kMeanOver)});
        part.middles.push_back(middle_of(*faces[i], from, inside(at), to, clip));
        part.middles.back().at_ms = at;
      }
      parts.push_back(std::move(part));
    }
    zoom = std::min(wanted.zoom_percent, framing.largest_zoom(parts));
    framing.zoom(zoom);
    if (Framing::limit(framing.across()) < 1 && Framing::limit(framing.down()) < 1) {
      return nothing("the picture of clip " + clip.id +
                     " just fills the video, so it can't be moved; a zoom makes room");
    }
    std::vector<std::vector<Position>> places;
    std::size_t count = 0;
    for (const ShotPart& part : parts) {
      std::vector<Position> all;
      for (const Middle& middle : part.middles) all.push_back(framing.position(middle));
      if (all.empty()) all.push_back({.at_ms = part.start_ms});  // no face: the middle
      places.push_back(fewer(all));
      if (backwards && places.size() > 1) {
        const auto [before, after] = around_change(clip, part.start_ms, fps);
        Position last = places[places.size() - 2].back();
        places.back().front().at_ms = after;
        if (last.at_ms < before) {
          last.at_ms = before;
          places[places.size() - 2].push_back(last);
          ++count;
        }
      }
      count += places.back().size();
    }
    if (count <= kMostKeyframes) {
      keyframes = keyframes_for(places, !backwards);
      break;
    }
  }
  if (!keyframes) return nothing("the face moves too much for one clip; split " + clip.id);

  const bool was_animated =
      std::ranges::any_of(std::vector<std::string>{"scale_percent", "x_percent", "y_percent"},
                          [&](const std::string& name) { return keyframes_of(clip, name); });
  // A constant value also ends the animation of its property.
  Object properties;
  properties["clip_ids"] = Generic(Array{Generic(clip.id)});
  properties["fit"] = Generic("contain");
  properties["scale_percent"] = Generic(framing.scale);
  if (keyframes->same_x) properties["x_percent"] = Generic(keyframes->first_x);
  if (keyframes->same_y) properties["y_percent"] = Generic(keyframes->first_y);
  edit.requests.push_back({"set_clip_properties", Generic(properties)});
  const auto animate = [&](const char* property, const Array& values) {
    edit.requests.push_back(request("set_keyframes", {{"item_id", clip.id},
                                                      {"property", property},
                                                      {"keyframes", values},
                                                      {"mode", "replace"}}));
  };
  if (!keyframes->same_x) animate("x_percent", keyframes->x);
  if (!keyframes->same_y) animate("y_percent", keyframes->y);
  edit.count = static_cast<std::int64_t>(
      std::ranges::count_if(faces, [](const Face* face) { return face != nullptr; }));
  edit.details["scale_percent"] = Generic(framing.scale);
  if (zoom < wanted.zoom_percent) {
    edit.details["zoom_percent"] = Generic(zoom);
    notes.add("the zoom was lowered to " + std::to_string(zoom) +
              ", or the face would be outside the picture");
  }
  if (was_animated) notes.add("the clip's old keyframes for size and place were replaced");
  if (stabilise_percent(clip) > 0) {
    notes.add(clip.id + " is stabilised, so the face may stand beside its place; please check");
  }
  notes.write(edit.notes);
  return edit;
}

PlannedEditTool blur_faces_tool() {
  return planned_tool<BlurFacesParams>(
      kBlurFaces,
      "Blur or pixelate the faces in clips, wherever they move, in one step; also to change how "
      "strong the blur on faces is, or to remove it. The app knows where the faces are. Call it "
      "again after a clip was given another part of its file.",
      [](const ProjectDocument& document, const BlurFacesParams& p, const FootageIndexes& indexes,
         const std::vector<AssetInfo>& assets) {
        BlurFaces wanted;
        if (const auto& ids = p.clip_ids.value(); ids && !ids->empty()) {
          wanted.clip_ids = *ids;
        } else {
          const Track& track = inspect_track(document, kBlurFaces, p.track_id.value());
          if (!is_video(track)) {
            throw OperationError(kBlurFaces, "track_kind_mismatch", "select a video track",
                                 "track_id");
          }
          for (const Clip& clip : *clips_of(track)) wanted.clip_ids.push_back(clip.id);
        }
        if (const auto& faces = p.faces.value()) wanted.faces = faces->value();
        if (const auto& effect = p.effect.value()) wanted.effect = effect->name();
        if (const auto& amount = p.amount_percent.value()) wanted.amount_percent = amount->value();
        wanted.remove = p.remove.value().value_or(false);
        return plan_blur_faces(document, indexes, assets, wanted);
      });
}

PlannedEditTool follow_face_tool() {
  return planned_tool<FollowFaceParams>(
      kFollowFace,
      "Keep a face in the picture, such as the speaker in a vertical version of a wide video: "
      "makes the clip fill the video and moves it with the face, in one step. Replaces the clip's "
      "size and place.",
      [](const ProjectDocument& document, const FollowFaceParams& p, const FootageIndexes& indexes,
         const std::vector<AssetInfo>& assets) {
        return plan_follow_face(document, indexes, assets,
                                {.clip_id = p.clip_id.value(),
                                 .face = p.face.value(),
                                 .zoom_percent = static_cast<int>(raw(p.zoom_percent))});
      });
}

PerceptionTool list_faces_spec() {
  return tool<ListFacesParams>(
      kListFaces,
      "The faces in the clips of a track, longest first: when and where each can be seen (its "
      "middle and size, in percent of the clip's picture). Nobody is recognised: the same person "
      "gets another id after a cut. To find out who is who, look at these times with view_frames.",
      list_faces);
}

}  // namespace editor
