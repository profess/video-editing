#include "agent/tools/cut_ranges.hpp"

#include <algorithm>

#include "footage/tokens.hpp"

namespace editor {

using rfl::Generic;

void check_part(const std::string& op, const OptionalStart& start, const OptionalEnd& end) {
  const auto& from = start.value();
  const auto& to = end.value();
  if (from && to && to->value() <= from->value()) {
    throw OperationError(op, "params_invalid", "end_ms must be greater than start_ms");
  }
}

std::vector<Silence> silences_in(const TimelineFootage& footage, const OptionalStart& start,
                                 const OptionalEnd& end, Ms shortest) {
  std::vector<Silence> silences;
  for (Silence silence : footage.silences) {
    if (const auto& from = start.value()) {
      silence.start_ms = std::max(silence.start_ms, from->value());
    }
    if (const auto& to = end.value()) silence.end_ms = std::min(silence.end_ms, to->value());
    const Ms length = silence.end_ms - silence.start_ms;
    if (length > 0 && length >= shortest) silences.push_back(silence);
  }
  return silences;
}

std::vector<Word> fillers_in(const TimelineFootage& footage, const OptionalStart& start,
                             const OptionalEnd& end) {
  std::vector<Word> fillers = footage.words();
  std::erase_if(fillers, [&](const Word& word) {
    const Ms middle = (word.start_ms + word.end_ms) / 2;
    const auto& from = start.value();
    const auto& to = end.value();
    return (from && middle < from->value()) || (to && middle >= to->value()) ||
           !is_filler(word.text);
  });
  return fillers;
}

void note_silences(const TimelineFootage& footage, bool none, Ms shortest, Generic::Object& data) {
  if (const auto files = footage.waiting_for("silences"); !files.empty()) {
    data["pending"] = Generic(to_array(files));
    data["note"] = Generic("silence detection is still running for these files");
  } else if (none) {
    data["note"] = Generic("no silence of at least " + std::to_string(shortest) +
                           " ms found in the range (or no audio, or silence detection failed)");
  }
}

void note_transcript(const TimelineFootage& footage, Generic::Object& data) {
  const std::vector<std::string> partly = footage.partly_indexed("transcript");
  if (!partly.empty()) data["partly_indexed"] = Generic(to_array(partly));
  if (const auto files = footage.waiting_for("transcript"); !files.empty()) {
    data["pending"] = Generic(to_array(files));
    data["note"] = Generic("transcription is still running for these files");
  } else if (footage.sentences.empty() && partly.empty()) {
    data["note"] = Generic("no speech found (no audio, nothing said, or transcription failed)");
  }
}

}  // namespace editor
