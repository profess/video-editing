#include "agent/progress.hpp"

#include <algorithm>
#include <map>
#include <sstream>
#include <string_view>
#include <utility>

#include "document/text.hpp"

namespace editor {
namespace {

/// Measured: 4.1 to 4.4 for a request, about 3 for an answer
/// (plans/results/30-agent-progress-measurements-2027-01-01.md). Higher keeps the estimate low.
constexpr double kBytesPerToken = 4.5;
constexpr std::size_t kMaxSentence = 120;

std::int64_t tokens_of(std::size_t bytes) {
  return static_cast<std::int64_t>(static_cast<double>(bytes) / kBytesPerToken);
}

/// What the model says to the user before it calls tools. Empty if that is missing, or looks like
/// its thinking: long, or with ids and names of tools.
std::string sentence_of(const std::string& content) {
  std::istringstream lines(content);
  std::string line;
  while (line.empty() && std::getline(lines, line)) line = strip(line);
  const bool usable =
      decode_utf8(line).size() <= kMaxSentence && line.find_first_of("_`{") == std::string::npos;
  return usable ? line : "";
}

}  // namespace

std::string activity_of(const std::string& tool) {
  static const std::map<std::string, std::string, std::less<>> activities = {
      // Looking things up
      {"get_project", "Looking at the timeline"},
      {"get_clips", "Looking at the timeline"},
      {"find_texts", "Looking at the texts"},
      {"list_assets", "Looking through the library"},
      {"get_media_info", "Looking through the library"},
      {"get_transcript", "Reading what is said"},
      {"find_in_transcript", "Searching what is said"},
      {"get_silences", "Looking for pauses"},
      {"find_fillers", "Looking for filler words"},
      {"search_footage", "Searching the footage"},
      {"get_asset_footage", "Searching the footage"},
      {"view_frames", "Looking at the picture"},
      {"get_beats", "Listening for the beat"},
      {"find_highlights", "Looking for highlights"},
      {"list_faces", "Looking for faces"},
      // Clips
      {"add_clip", "Adding a clip"},
      {"place_clips", "Placing clips"},
      {"delete_clip", "Deleting a clip"},
      {"move_clip", "Moving a clip"},
      {"trim_clip", "Trimming a clip"},
      {"retime_clip", "Changing a clip's speed over time"},
      {"split_clip", "Splitting a clip"},
      {"join_clips", "Joining clips"},
      {"replace_clip", "Replacing a clip"},
      {"copy_items", "Copying clips, texts and shapes"},
      {"roll_slip_slide", "Adjusting a cut"},
      {"close_gaps", "Closing the gaps"},
      {"remove_ranges", "Cutting out parts"},
      {"cut_silences", "Cutting the pauses"},
      {"cut_fillers", "Cutting the filler words"},
      {"split_at_shots", "Splitting at the shots"},
      // Looks and sound
      {"set_clip_properties", "Adjusting the sound and picture"},
      {"copy_properties", "Copying a look to other clips"},
      {"set_effects", "Changing the effects"},
      {"set_sound_effects", "Changing the sound"},
      {"set_master_volume", "Changing the volume"},
      {"set_mask", "Choosing a part of the picture"},
      {"set_transition", "Working on the transitions"},
      {"set_processing", "Improving the footage"},
      {"blur_faces", "Blurring faces"},
      {"follow_face", "Following a face"},
      {"set_keyframes", "Animating clips, texts and shapes"},
      // Texts
      {"add_text", "Adding a text"},
      {"update_text", "Changing a text"},
      {"delete_text", "Deleting a text"},
      {"set_text_style", "Styling the texts"},
      {"split_text", "Splitting a text"},
      {"join_texts", "Joining texts"},
      {"replace_in_texts", "Correcting the texts"},
      {"add_captions", "Writing captions"},
      {"make_captions", "Making captions"},
      {"level_clips", "Matching the loudness"},
      {"set_loudness", "Changing the loudness"},
      // Shapes
      {"add_shape", "Adding a shape"},
      {"update_shape", "Changing a shape"},
      {"delete_shape", "Deleting a shape"},
      // Tracks
      {"add_track", "Adding a track"},
      {"update_track", "Changing a track"},
      {"move_track", "Moving a track"},
      {"delete_track", "Deleting a track"},
      {"resize_project", "Changing the size"},
  };
  const auto found = activities.find(tool);
  return found == activities.end() ? "" : found->second;
}

ProgressTracker::ProgressTracker(std::size_t first_request_bytes, OnProgress on_progress)
    : on_progress_(std::move(on_progress)), last_call_{.sent = tokens_of(first_request_bytes)} {}

void ProgressTracker::writing(const Writing& writing) {
  if (call_ && call_->attempt != writing.attempt) broke_off();
  if (!call_) call_ = Call{.attempt = writing.attempt};
  call_->written = tokens_of(writing.bytes) + writing.thinking_tokens;

  const auto& tools = writing.so_far.tool_calls;
  if (tools.size() > call_->tools) {
    if (call_->tools == 0) {
      // What was said before the first tool is complete now.
      const std::string sentence = sentence_of(writing.so_far.content.value_or(""));
      call_->explained = !sentence.empty();
      if (call_->explained) progress_.activity = sentence;
    }
    call_->tools = tools.size();
  }
  // A server can send the call's id before its name. Reconsider the name as it arrives.
  if (!tools.empty() && !call_->explained) {
    const std::string activity = activity_of(tools.back().name);
    if (!activity.empty()) progress_.activity = activity;
  }
  report();
}

TokenUsage ProgressTracker::answered(const std::optional<TokenUsage>& usage) {
  if (usage) last_call_ = *usage;
  spent_ += usage ? *usage : estimate();
  call_.reset();
  report();
  return spent_;
}

TokenUsage ProgressTracker::broke_off() {
  if (call_) spent_ += estimate();  // else nothing came, as with a key that is refused
  call_.reset();
  report();
  return spent_;
}

void ProgressTracker::working_on(std::string activity) {
  progress_.activity = std::move(activity);
  report();
}

TokenUsage ProgressTracker::estimate() const {
  return {.sent = last_call_.sent,
          .cached = last_call_.cached,
          .written = call_ ? call_->written : 0,
          .estimated = true};
}

void ProgressTracker::report() {
  const std::int64_t total = spent_.fresh() + (call_ ? call_->written : 0);
  progress_.tokens = std::max(progress_.tokens, total);
  if (on_progress_) on_progress_(progress_);
}

}  // namespace editor
