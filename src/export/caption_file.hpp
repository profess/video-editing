// Captions as text files: SRT and WebVTT (plan 26 §4.4, §4.7). Pure functions.
#pragma once

#include <string>
#include <vector>

#include "document/timeline.hpp"

namespace editor {

struct Cue {
  Ms start_ms = 0;
  Ms end_ms = 0;
  std::string text;
  bool operator==(const Cue&) const = default;
};

/// The texts of an overlay track, moved so that `from` is 0; those outside are left out.
std::vector<Cue> cues_of(const Track& track, Ms from, Ms to);

/// One after the other, for a player that shows one at a time: cut at every start and end, with
/// all texts of that time, one per line.
std::vector<Cue> without_overlaps(const std::vector<Cue>& cues);

// Empty lines inside a text are left out, because they would end the cue.
std::string to_srt(const std::vector<Cue>& cues);
std::string to_vtt(const std::vector<Cue>& cues);

/// Reads either, without formatting, in the order of the file. Cues without text or length are
/// left out. Throws std::runtime_error: "This is not a caption file."
std::vector<Cue> read_captions(const std::string& content);

}  // namespace editor
