#include "operations/describe.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <regex>

#include "document/effects.hpp"
#include "document/sound_effects.hpp"
#include "document/transition_kinds.hpp"

namespace editor {
namespace {

using rfl::Generic;

/// The params of one operation, read leniently: they are only described.
struct Params {
  Generic::Object fields;

  explicit Params(const Generic& params) : fields(params.to_object().value_or(Generic::Object())) {}

  std::optional<Generic> get(const std::string& name) const {
    const auto value = fields.get(name);
    if (!value || value->is_null()) return std::nullopt;
    return *value;
  }
  bool flag(const std::string& name) const {
    const auto value = get(name);
    return value && value->to_bool().value_or(false);
  }
  std::string text(const std::string& name) const {
    const auto value = get(name);
    return value ? value->to_string().value_or("") : "";
  }
  std::string number(const std::string& name) const {
    const auto value = get(name);
    const auto given = value ? value->to_int64() : rfl::error("missing");
    return given ? std::to_string(*given) : "?";
  }
  std::string time(const std::string& name) const {
    const auto value = get(name);
    const auto ms = value ? value->to_int64() : rfl::error("missing");
    return ms ? format_short(*ms) : "?";
  }
  std::string on_new_track() const {
    const auto track = get("new_track");
    return track ? " on a new " + Params(*track).text("kind") + " track" : "";
  }
};

/// "a clip", "9 clips".
std::string counted(const Params& p, const char* list, const std::string& one) {
  const auto values = p.get(list);
  const std::size_t count = values ? values->to_array().value_or(Generic::Array()).size() : 0;
  return count == 1 ? (one == "item" ? "an " : "a ") + one
                    : std::to_string(count) + " " + one + "s";
}

const std::vector<std::pair<std::string, std::string>>& property_names() {
  static const std::vector<std::pair<std::string, std::string>> names = {
      {"speed_percent", "speed"},
      {"volume_percent", "volume"},
      {"muted", "mute"},
      {"fade_in_ms", "fade in"},
      {"fade_out_ms", "fade out"},
      {"pan_percent", "left/right balance"},
      {"channels", "channels"},
      {"opacity_percent", "opacity"},
      {"scale_percent", "scale"},
      {"x_percent", "horizontal position"},
      {"y_percent", "vertical position"},
      {"rotation_degrees", "rotation"},
      {"fit", "fit"},
      {"brightness_percent", "brightness"},
      {"contrast_percent", "contrast"},
      {"saturation_percent", "saturation"},
      {"warmth_percent", "warmth"},
      {"shake_percent", "shake"},
      {"flip_x", "horizontal flip"},
      {"flip_y", "vertical flip"},
      {"disabled", "on/off switch"}};
  return names;
}

std::string property_name(const std::string& field) {
  for (const auto& [name, words] : property_names()) {
    if (name == field) return words;
  }
  return field;
}

/// "blur, glow and waves"
std::string listed(const std::vector<std::string>& names) {
  std::string text;
  for (std::size_t i = 0; i < names.size(); ++i) {
    text += (i == 0 ? "" : i + 1 == names.size() ? " and " : ", ") + names[i];
  }
  return text;
}

std::string describe_properties(const Params& p) {
  std::vector<std::string> given;
  for (const auto& [field, name] : property_names()) {
    if (p.get(field)) given.emplace_back(name);
  }
  const std::string clips = counted(p, "clip_ids", "clip");
  if (given == std::vector<std::string>{"speed"}) {
    const std::int64_t speed = p.get("speed_percent")->to_int64().value_or(100);
    return "Changed the speed of " + clips + " to " + std::to_string(speed) + " %";
  }
  if (given.size() > 3) {
    return "Changed " + std::to_string(given.size()) + " properties of " + clips;
  }
  return "Changed " + listed(given) + " of " + clips;
}

std::string lower(std::string name) {
  for (char& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return name;
}

/// The label of a type in lower case. `kinds` is the table of the picture's or sound's effects.
template <class Kind>
std::string effect_name(const std::vector<Kind>& kinds, const std::string& type) {
  const auto kind = std::ranges::find(kinds, type, &Kind::type);
  return lower(kind == kinds.end() ? type : kind->label);
}

/// `sort`: "" or "sound ".
template <class Kind>
std::string describe_effects(const Params& p, const std::vector<Kind>& kinds,
                             const std::string& sort) {
  const auto given = p.get("effects");
  std::vector<std::string> names;
  for (const Generic& effect :
       given ? given->to_array().value_or(Generic::Array()) : Generic::Array()) {
    names.push_back(effect_name(kinds, Params(effect).text("type")));
  }
  const std::string clips = counted(p, "clip_ids", "clip");
  const std::string mode = p.text("mode");
  if (mode == "replace") {
    return (names.empty() ? "Removed all " : "Changed the ") + sort + "effects of " + clips;
  }
  const std::string what =
      names.size() > 3 ? std::to_string(names.size()) + " " + sort + "effects" : listed(names);
  return mode == "remove" ? "Removed " + what + " of " + clips : "Added " + what + " to " + clips;
}

/// Whether a `mask` in params is a person: 1, or -1 for everything else. 0 for other areas.
int person_in(const Params& p) {
  const auto given = p.get("mask");
  if (!given) return 0;
  const Params mask(*given);
  const auto areas = mask.get("areas");
  const auto list = areas ? areas->to_array().value_or(Generic::Array()) : Generic::Array();
  if (list.empty() || Params(list.front()).text("shape") != "person") return 0;
  return mask.flag("inverted") ? -1 : 1;
}

std::string describe_mask(const Params& p) {
  const std::string clips = counted(p, "clip_ids", "clip");
  const std::string type = p.text("effect");
  if (p.flag("remove")) {
    return type.empty() ? "Removed the crop of " + clips
                        : "Let the " + effect_name(effect_kinds(), type) +
                              " cover the whole picture of " + clips;
  }
  if (const int person = person_in(p)) {
    if (!type.empty()) {
      return "Limited the " + effect_name(effect_kinds(), type) + " of " + clips +
             (person > 0 ? " to the person" : " to the background");
    }
    return person > 0 ? "Cut out the person in " + clips : "Took the person out of " + clips;
  }
  return type.empty() ? "Cropped " + clips
                      : "Limited the " + effect_name(effect_kinds(), type) + " of " + clips +
                            " to a part of the picture";
}

std::string describe_transition(const Params& p) {
  const auto kind = std::ranges::find(transition_kinds(), p.text("type"), &TransitionKind::type);
  if (kind == transition_kinds().end()) {
    return "Removed the transition of " + counted(p, "clip_ids", "clip");
  }
  const std::string name = lower(kind->label);
  return (kind->group == "fade" ? "Added a " + name : "Added a transition (" + name + ")") +
         " to " + counted(p, "clip_ids", "cut");
}

std::string describe_processing(const Params& p) {
  static const std::vector<std::pair<std::string, std::string>> names = {
      {"stabilise_percent", "stabilising"},
      {"picture_noise_percent", "picture noise reduction"},
      {"deinterlace", "deinterlacing"},
      {"smooth_motion", "smooth slow motion"},
      {"isolate_voice_percent", "voice isolation"}};
  std::vector<std::string> on, off;
  for (const auto& [field, name] : names) {
    const auto value = p.get(field);
    if (!value) continue;
    const bool given = value->to_bool().value_or(value->to_int64().value_or(0) != 0);
    (given ? on : off).push_back(name);
  }
  const std::string clips = counted(p, "clip_ids", "clip");
  if (on.empty()) return "Took " + listed(off) + " away from " + clips;
  return "Gave " + clips + " " + listed(on) +
         (off.empty() ? "" : " and took " + listed(off) + " away");
}

/// "0:00.5 later"
std::string shift(const Params& p, const std::string& field) {
  const auto value = p.get(field);
  const std::int64_t by = value ? value->to_int64().value_or(0) : 0;
  return format_short(std::abs(by)) + (by < 0 ? " earlier" : " later");
}

std::string describe_retime(const Params& p) {
  const std::string mode = p.text("mode");
  if (mode == "ramp") return "Changed the speed of a clip over time";
  if (mode == "reverse") return "Turned a clip around";
  if (mode == "freeze")
    return "Froze a picture at " + p.time("at_ms") + " for " + p.time("hold_ms");
  if (mode == "boomerang") return "Made a clip play forwards and back";
  if (mode == "loop") {
    const auto times = p.get("times");
    return "Repeated a clip " + std::to_string(times ? times->to_int64().value_or(2) : 2) +
           " times";
  }
  if (mode == "fit") return "Fitted a clip to " + p.time("duration_ms");
  return "Made a clip play normally";
}

std::string describe_roll_slip_slide(const Params& p) {
  const std::string mode = p.text("mode");
  if (mode == "roll") return "Moved a cut " + shift(p, "by_ms");
  if (mode == "slip") return "Slipped a clip to " + shift(p, "by_ms") + " in its file";
  return "Slid a clip " + shift(p, "by_ms") + " between its neighbours";
}

std::string describe_copied_properties(const Params& p) {
  const auto given = p.get("parts");
  std::vector<std::string> parts;
  for (const Generic& part :
       given ? given->to_array().value_or(Generic::Array()) : Generic::Array()) {
    parts.push_back(part.to_string().value_or(""));
  }
  const std::string what = parts.size() == 5 ? "properties" : listed(parts);
  return "Copied the " + what + " of a clip to " + counted(p, "clip_ids", "clip");
}

}  // namespace

std::string describe_operation(const std::string& op, const Generic& params) {
  const Params p(params);
  if (op == "add_track") return "Added a " + p.text("kind") + " track";
  if (op == "update_track") {
    if (p.get("name")) return "Renamed a track to " + p.text("name");
    const bool sound = p.get("volume_percent") || p.get("pan_percent") || p.get("duck_percent");
    return sound ? "Changed the sound of a track" : "Changed track settings";
  }
  if (op == "move_track") return "Reordered a track";
  if (op == "delete_track") return "Deleted a track";
  if (op == "add_clip") {
    const std::string at =
        p.get("timeline_start_ms") ? "at " + p.time("timeline_start_ms") : "at the end";
    return "Added a clip " + at + p.on_new_track() + (p.flag("overwrite") ? ", overwriting" : "");
  }
  if (op == "place_clips") return "Added " + counted(p, "clips", "clip") + p.on_new_track();
  if (op == "delete_clip") {
    return p.flag("ripple") ? "Deleted a clip and closed the gap" : "Deleted a clip";
  }
  if (op == "move_clip") {
    return "Moved a clip to " + p.time("timeline_start_ms") + p.on_new_track() +
           (p.flag("overwrite") ? ", overwriting" : "");
  }
  if (op == "trim_clip") {
    std::string parts;
    if (p.get("new_start_ms")) parts = "from " + p.time("new_start_ms");
    if (p.get("new_end_ms")) parts += (parts.empty() ? "to " : " to ") + p.time("new_end_ms");
    if (p.get("source_in_ms")) parts = "in " + p.time("source_in_ms");
    if (p.get("source_out_ms")) {
      parts += (parts.empty() ? "out " : ", out ") + p.time("source_out_ms");
    }
    return "Trimmed a clip (" + parts + ")" + (p.flag("ripple") ? ", ripple" : "");
  }
  if (op == "set_clip_properties") return describe_properties(p);
  if (op == "retime_clip") return describe_retime(p);
  if (op == "set_effects") return describe_effects(p, effect_kinds(), "");
  if (op == "set_sound_effects") return describe_effects(p, sound_effect_kinds(), "sound ");
  if (op == "set_master_volume") {
    const auto volume = p.get("volume_percent");
    return "Changed the volume of the video to " +
           std::to_string(volume ? volume->to_int64().value_or(100) : 100) + " %";
  }
  if (op == "set_processing") return describe_processing(p);
  if (op == "set_mask") return describe_mask(p);
  if (op == "set_transition") return describe_transition(p);
  if (op == "set_keyframes") {
    const auto keyframes = p.get("keyframes");
    const bool none = !keyframes || keyframes->to_array().value_or(Generic::Array()).empty();
    if (none) return "Removed an animation";
    if (const std::string effect = p.text("effect"); !effect.empty()) {
      return "Animated the " + effect_name(effect_kinds(), effect) + " of a clip";
    }
    return "Animated the " + property_name(p.text("property")) + " of an item";
  }
  if (op == "roll_slip_slide") return describe_roll_slip_slide(p);
  if (op == "copy_items") {
    return "Copied " + counted(p, "item_ids", "item") + " to " + p.time("to_ms");
  }
  if (op == "replace_clip") return "Replaced the file of a clip";
  if (op == "close_gaps") return "Closed the gaps of a track";
  if (op == "join_clips") {
    return "Joined " + counted(p, "clip_ids", "clip") + " with what comes before";
  }
  if (op == "copy_properties") return describe_copied_properties(p);
  if (op == "split_clip") return "Split a clip at " + p.time("at_ms");
  if (op == "remove_ranges") {
    const auto ranges = p.get("ranges");
    const std::size_t count = ranges ? ranges->to_array().value_or(Generic::Array()).size() : 0;
    return "Cut out " + std::to_string(count) + (count == 1 ? " range" : " ranges");
  }
  if (op == "add_text") {
    return "Added text “" + p.text("text") + "” at " + p.time("timeline_start_ms");
  }
  if (op == "update_text") {
    return p.get("text") ? "Changed text to “" + p.text("text") + "”" : "Changed a text item";
  }
  if (op == "delete_text") return "Deleted a text item";
  if (op == "add_shape") {
    const std::string shape = p.text("shape");
    const bool vowel = shape == "ellipse" || shape == "arrow";
    return (p.flag("new_track_below") ? "Added a background of " : "Added ") +
           std::string(vowel ? "an " : "a ") + shape + " at " + p.time("timeline_start_ms");
  }
  if (op == "update_shape") return "Changed a shape";
  if (op == "delete_shape") return "Deleted a shape";
  if (op == "resize_project") {
    return "Changed the size to " + p.number("width") + " × " + p.number("height");
  }
  if (op == "add_captions") {
    return (p.text("mode") == "add" ? "Added more captions: " : "Made captions: ") +
           counted(p, "captions", "text");
  }
  if (op == "set_text_style") {
    return "Changed the look of " +
           (p.get("track_id") ? "all texts on a track" : counted(p, "text_ids", "text"));
  }
  if (op == "split_text") return "Split a text at " + p.time("at_ms");
  if (op == "join_texts") return "Joined " + counted(p, "text_ids", "text");
  if (op == "replace_in_texts") {
    return p.text("replace").empty()
               ? "Removed “" + p.text("find") + "” from the texts"
               : "Replaced “" + p.text("find") + "” with “" + p.text("replace") + "” in the texts";
  }
  std::string name = op;
  for (char& c : name) c = c == '_' ? ' ' : c;
  return name;
}

std::string plain_message(const OperationError& error) {
  static const std::map<std::string, std::string> messages = {
      {"overlap", "There is another clip in the way."},
      {"clips_overlap", "Two of the new clips overlap."},
      {"track_locked", "This track is locked."},
      {"ripple_blocked", "Clips on another track are in the way. Turn off its Sync, or move them."},
      {"too_short", "Nothing can be shorter than one frame."},
      {"negative_time", "Nothing can start before 0:00."},
      {"source_range_invalid", "The file has nothing there. Choose times within its length."},
      {"outside_clip", "Choose a time inside the clip."},
      {"last_video_track", "A project needs at least one video track."},
      {"clip_not_found", "The clip is gone."},
      {"text_not_found", "The text is gone."},
      {"shape_not_found", "The shape is gone."},
      {"track_not_found", "The track is gone."},
      {"asset_not_found", "The file is not part of the project."},
      {"no_overlay_track", "Add an overlay track first."},
      {"text_empty", "The text can’t be empty."},
      {"text_too_long", "The text can have at most 200 characters."},
      {"asset_has_no_audio", "This file has no sound."},
      {"asset_has_no_video", "Audio-only files can’t go on a video track."},
      {"nothing_to_change", "Nothing would change."},
      {"track_kind_mismatch", "That doesn’t fit this kind of track."},
      {"speed_unsupported_on_audio", "Speed works only for clips on video tracks."},
      {"fades_too_long", "The fades are longer than the clip."},
      {"stacked_clips",
       "These clips lie over each other. Change them one at a time, without moving what comes "
       "after."},
      {"no_clip_before", "There is no clip right before this one."},
      {"no_neighbours", "No clip touches this one. Drag it to move it."},
      {"cannot_join", "These clips don’t belong together: only what was split can be joined."},
      {"transition_kind_mismatch", "That transition doesn’t fit this kind of track."},
      {"transition_too_long", "The transition is longer than one of its clips."},
      {"transition_too_short", "The transition is too short to be seen."},
      {"item_not_found", "The item is gone."},
      {"keyframe_outside_item", "The keyframe lies outside the item."},
      {"keyframes_not_increasing", "Two keyframes are at the same time."},
      {"value_out_of_range", "This value isn’t possible here."},
      {"too_many_keyframes", "An animation can have at most 64 keyframes."},
      {"setting_not_available", "This type doesn’t have that setting."},
      {"no_sound", "This file has no sound."},
      {"amount_is_animated",
       "The strength of this effect changes over time. Remove its keyframes first."},
      {"time_map_fixed",
       "The speed of this clip changes, so this isn’t possible. It can be made shorter, or set to "
       "normal first."},
      {"speed_not_possible", "The speed must be from 10 to 1600 %."},
      {"too_many_points", "The speed of this clip changes too often."},
      {"keyframes_need_one_direction",
       "This needs clips that run in one direction, without a freeze or a loop."},
      {"easing_not_possible",
       "Hold, overshoot and bounce don’t work on a clip that runs backwards."},
      {"too_many_effects", "A clip can have at most 8 effects."},
      {"effect_not_found", "A clip doesn’t have this effect."},
      {"effect_ambiguous", "A clip has this effect twice. Change one clip at a time."},
      {"mask_is_searched", "This area follows faces. It can only be softened or removed."},
      {"mask_moves_when_stabilised",
       "Blurred faces and moving masks don’t go together with stabilising. Remove one of them "
       "first."},
      {"places_not_increasing", "Two places of the area are at the same time."},
      {"words_mismatch", "The times of the words don’t fit the text."},
      {"words_invalid", "The times of the words don’t fit the text."},
      {"cannot_split_text",
       "Put the playhead inside the text. It needs at least two words to be split."},
      {"no_captions", "There are no captions yet."},
      {"caption_track", "Captions have a track of their own. Other texts can’t go there."},
      {"texts_between", "Another text starts between these."},
      {"size_not_even", "Width and height must be even numbers."},
      {"property_not_applicable", "That doesn’t fit this kind of item."},
      {"not_on_this_mac", "Smooth slow motion needs macOS 15.4."},
  };
  if (error.rule == "size_too_heavy") {  // it names the largest size
    std::string text = error.what();
    text.front() = 'A';
    return text + ".";
  }
  const auto found = messages.find(error.rule);
  return found == messages.end() ? "This edit isn’t possible: " + std::string(error.what()) + "."
                                 : found->second;
}

std::string format_time(Ms ms) {
  const Ms total = std::abs(ms);
  const long long hours = total / 3'600'000;
  const long long minutes = total / 60'000 % 60;
  std::array<char, 24> front{};
  if (hours > 0) {
    std::snprintf(front.data(), front.size(), "%lld:%02lld", hours, minutes);
  } else {
    std::snprintf(front.data(), front.size(), "%lld", minutes);
  }
  std::array<char, 48> text{};
  std::snprintf(text.data(), text.size(), "%s%s:%02lld.%03lld", ms < 0 ? "-" : "", front.data(),
                static_cast<long long>(total / 1000 % 60), static_cast<long long>(total % 1000));
  return text.data();
}

std::string format_short(Ms ms) {
  std::string text = format_time(ms);
  while (text.ends_with('0')) text.pop_back();
  if (text.ends_with('.')) text.pop_back();
  return text;
}

std::optional<Ms> parse_time(const std::string& text) {
  static const std::regex form(R"(\s*(?:(?:(\d{1,3}):)?(\d{1,6}):)?(\d{1,9}(?:\.\d+)?)s?\s*)");
  std::smatch match;
  if (!std::regex_match(text, match, form)) return std::nullopt;
  const double hours = match[1].matched ? std::stod(match[1]) : 0;
  const double minutes = match[2].matched ? std::stod(match[2]) : 0;
  const double seconds = std::stod(match[3]);
  if (match[1].matched && minutes >= 60) return std::nullopt;
  if (match[2].matched && seconds >= 60) return std::nullopt;
  return std::llround(((hours * 60 + minutes) * 60 + seconds) * 1000);
}

}  // namespace editor
