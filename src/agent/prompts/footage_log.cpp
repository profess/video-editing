#include "agent/prompts/footage_log.hpp"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <vector>

#include "document/text.hpp"
#include "document/timeline.hpp"

namespace editor {
namespace {

struct Line {
  Ms start;
  int order;  // at the same time: shot, speech, silence
  std::string text;
};

std::string format_ms(Ms ms) {
  char text[32];
  std::snprintf(text, sizeof text, "%02lld:%02lld.%03lld", static_cast<long long>(ms / 60'000),
                static_cast<long long>(ms % 60'000 / 1000), static_cast<long long>(ms % 1000));
  return text;
}

std::string at(Ms ms) { return format_ms(ms) + " = " + std::to_string(ms); }

std::vector<Line> lines_of(const TimelineFootage& footage, bool with_speech) {
  std::vector<Line> lines;
  const auto add = [&](const auto& item, int order, const std::string& body) {
    lines.push_back({item.start_ms, order, time_range(item.start_ms, item.end_ms) + " " + body});
  };
  for (const Shot& shot : footage.shots) {
    add(shot, 0, shot.caption.value_or("").empty() ? "SHOT" : "SHOT: " + *shot.caption);
  }
  if (with_speech) {
    for (const Sentence& said : footage.sentences) add(said, 1, "SAID: \"" + said.text + "\"");
  }
  for (const Silence& silence : footage.silences) add(silence, 2, "SILENCE");
  std::ranges::stable_sort(lines, {},
                           [](const Line& line) { return std::pair(line.start, line.order); });
  return lines;
}

/// Characters of the lines, each with its line break.
std::size_t length(const std::vector<Line>& lines) {
  std::size_t total = 0;
  for (const Line& line : lines) total += character_count(line.text) + 1;
  return total;
}

}  // namespace

std::string join(const std::vector<std::string>& parts, const char* separator) {
  std::string out;
  for (const std::string& part : parts) {
    if (&part != &parts.front()) out += separator;
    out += part;
  }
  return out;
}

std::string time_range(Ms start, Ms end) { return "[" + at(start) + " → " + at(end) + "]"; }

std::string excerpt(const std::string& text, std::size_t most) {
  const std::u32string characters = decode_utf8(text);
  if (characters.size() <= most) return "\"" + text + "\"";
  return "\"" + strip(encode_utf8(characters.substr(0, most - 1))) + "…\"";
}

std::vector<std::string> indexing_notes(const TimelineFootage& footage) {
  std::vector<std::string> out;
  out.reserve(footage.partly.size() + footage.pending.size());
  for (const TimelineFootage::Partly& part : footage.partly) {
    out.push_back("Only partly indexed: " + part.file + ": " + part.text);
  }
  for (const auto& [file, layers] : footage.pending) {
    out.push_back("Still indexing " + file + ": " + join(layers, ", "));
  }
  return out;
}

std::string format_footage_log(const TimelineFootage& footage, std::size_t budget) {
  std::vector<Line> lines = lines_of(footage, true);
  std::vector<std::string> out;
  std::vector<std::string> notes;
  if (lines.empty()) notes.emplace_back("No footage index available yet.");
  if (length(lines) > budget + 1) {  // the last line needs no line break
    lines = lines_of(footage, false);
    notes.emplace_back("Transcript omitted for length: use get_transcript or find_in_transcript.");
    if (length(lines) > budget + 1) {
      std::size_t used = 0;
      const auto cut = std::ranges::find_if(lines, [&](const Line& line) {
        used += character_count(line.text) + 1;
        return used > budget;
      });
      if (cut != lines.end()) {
        notes.push_back("Log truncated at " + at(cut->start) +
                        ": use get_transcript and get_silences for later parts.");
        lines.erase(cut, lines.end());
      }
    }
  }
  out.reserve(out.size() + lines.size() + notes.size());
  for (const Line& line : lines) out.push_back(line.text);
  out.insert(out.end(), notes.begin(), notes.end());
  std::ranges::move(indexing_notes(footage), std::back_inserter(out));
  return join(out, "\n");
}

SourceLog format_source_log(const TimelineFootage& footage, std::size_t budget) {
  SourceLog log;
  std::vector<std::string> kept;
  std::size_t used = 0;
  for (const Line& line : lines_of(footage, true)) {
    used += character_count(line.text) + (kept.empty() ? 0 : 1);
    if (used > budget) {
      log.truncated_at_ms = line.start;
      break;
    }
    kept.push_back(line.text);
  }
  log.text = join(kept, "\n");
  return log;
}

}  // namespace editor
