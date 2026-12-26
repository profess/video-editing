#include "operations/describe.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <regex>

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

}  // namespace

std::string describe_operation(const std::string& op, const Generic& params) {
  const Params p(params);
  if (op == "add_track") return "Added a " + p.text("kind") + " track";
  if (op == "update_track") {
    return p.get("name") ? "Renamed a track to " + p.text("name") : "Changed track settings";
  }
  if (op == "move_track") return "Reordered a track";
  if (op == "delete_track") return "Deleted a track";
  if (op == "add_clip") {
    const std::string at =
        p.get("timeline_start_ms") ? "at " + p.time("timeline_start_ms") : "at the end";
    return "Added a clip " + at + p.on_new_track();
  }
  if (op == "delete_clip") {
    return p.flag("ripple") ? "Deleted a clip and closed the gap" : "Deleted a clip";
  }
  if (op == "move_clip") {
    return "Moved a clip to " + p.time("timeline_start_ms") + p.on_new_track();
  }
  if (op == "trim_clip") {
    std::string parts;
    if (p.get("source_in_ms")) parts = "in " + p.time("source_in_ms");
    if (p.get("source_out_ms")) {
      parts += (parts.empty() ? "out " : ", out ") + p.time("source_out_ms");
    }
    return "Trimmed a clip (" + parts + ")" + (p.flag("ripple") ? ", ripple" : "");
  }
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
  std::string name = op;
  for (char& c : name) c = c == '_' ? ' ' : c;
  return name;
}

std::string plain_message(const OperationError& error) {
  static const std::map<std::string, std::string> messages = {
      {"overlap", "There is another clip in the way."},
      {"track_locked", "This track is locked."},
      {"ripple_blocked", "Clips on another track are in the way. Turn off its Sync, or move them."},
      {"too_short", "A clip or text can’t be shorter than one frame."},
      {"negative_time", "Nothing can start before 0:00."},
      {"source_range_invalid", "The file has nothing there. Choose times within its length."},
      {"outside_clip", "Move the playhead inside a clip to split it."},
      {"last_video_track", "A project needs at least one video track."},
      {"clip_not_found", "The clip is gone."},
      {"text_not_found", "The text is gone."},
      {"track_not_found", "The track is gone."},
      {"asset_not_found", "The file is not part of the project."},
      {"no_overlay_track", "Add an overlay track first."},
      {"text_empty", "The text can’t be empty."},
      {"text_too_long", "The text can have at most 200 characters."},
      {"asset_has_no_audio", "This file has no sound."},
      {"asset_has_no_video", "Audio-only files can’t go on a video track."},
      {"nothing_to_change", "Nothing would change."},
      {"track_kind_mismatch", "That doesn’t fit this kind of track."},
  };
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
