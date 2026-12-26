#include "agent/prompts/outline.hpp"

#include <algorithm>
#include <array>
#include <iterator>
#include <vector>

#include "agent/prompts/footage_log.hpp"
#include "document/timeline.hpp"

namespace editor {
namespace {

constexpr Ms kMinute = 60'000;
constexpr Ms kMaxSections = 50;

struct Section {
  std::size_t words = 0;
  std::string said;  // its first sentences
  bool has_shots = false;
  const Shot* shown = nullptr;  // the described shot that takes the most of it
  Ms shown_ms = 0;
  std::size_t silences = 0;
  Ms silence_ms = 0;
};

std::string line_of(const Section& section, Ms start, Ms end, std::size_t most) {
  std::string line = time_range(start, end);
  if (section.words > 0) {
    line += " SAID (" + std::to_string(section.words) + (section.words == 1 ? " word)" : " words)");
    if (!section.said.empty()) line += ": " + excerpt(section.said, most);
  }
  if (section.has_shots) {
    // With its own time, or the model takes that of the section.
    line += section.shown ? " SHOWN at " + std::to_string(section.shown->start_ms) + "-" +
                                std::to_string(section.shown->end_ms) + ": " +
                                excerpt(section.shown->caption.value_or(""), most)
                          : " SHOWN: (not described)";
  }
  if (section.silences > 0) {
    line += " " + std::to_string(section.silences) +
            (section.silences == 1 ? " silence, " : " silences, ") +
            std::to_string(section.silence_ms) + " ms";
  }
  return line;
}

}  // namespace

Ms section_length(Ms duration_ms) {
  for (const Ms minutes : {1, 2, 5, 10, 15, 30}) {
    if (duration_ms <= kMaxSections * minutes * kMinute) return minutes * kMinute;
  }
  return (duration_ms + kMaxSections - 1) / kMaxSections;
}

std::string footage_outline(const TimelineFootage& footage, Ms duration_ms) {
  constexpr std::size_t kExcerpt = 90;
  constexpr std::size_t kShortExcerpt = 60;
  const Ms length = section_length(duration_ms);
  std::vector<Section> sections(static_cast<std::size_t>((duration_ms + length - 1) / length));
  if (sections.empty()) return format_footage_log(footage);
  const auto section_at = [&](Ms at) -> Section& {
    return sections[std::min(static_cast<std::size_t>(at / length), sections.size() - 1)];
  };

  for (const Sentence& sentence : footage.sentences) {
    for (const Word& word : sentence.words) ++section_at((word.start_ms + word.end_ms) / 2).words;
    std::string& said = section_at(sentence.start_ms).said;
    if (character_count(said) <= kExcerpt) said += (said.empty() ? "" : " ") + sentence.text;
  }
  for (const Shot& shot : footage.shots) {
    for (Ms start = shot.start_ms / length * length; start < shot.end_ms; start += length) {
      Section& section = section_at(start);
      section.has_shots = true;
      if (shot.caption.value_or("").empty()) continue;
      const Ms inside = std::min(shot.end_ms, start + length) - std::max(shot.start_ms, start);
      if (inside > section.shown_ms) {
        section.shown = &shot;
        section.shown_ms = inside;
      }
    }
  }
  for (const Silence& silence : footage.silences) {
    Section& section = section_at(silence.start_ms);
    ++section.silences;
    section.silence_ms += silence.end_ms - silence.start_ms;
  }

  const auto write = [&](std::size_t most) {
    std::vector<std::string> lines = {
        "Outline in sections of " + std::to_string(length) +
        " ms, because the full log is too long. SAID is only how a section begins, SHOWN only one "
        "of "
        "its shots. Details: search_footage, get_transcript, get_silences, and get_asset_footage "
        "for all shots and whole sentences of a file (source times)."};
    for (std::size_t i = 0; i < sections.size(); ++i) {
      const Ms start = static_cast<Ms>(i) * length;
      lines.push_back(line_of(sections[i], start, std::min(start + length, duration_ms), most));
    }
    std::ranges::move(indexing_notes(footage), std::back_inserter(lines));
    return join(lines, "\n");
  };
  std::string outline = write(kExcerpt);
  if (character_count(outline) > kFootageLogBudget) outline = write(kShortExcerpt);
  return outline;
}

}  // namespace editor
