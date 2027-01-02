#include "app/editor/caption_import.hpp"

#include <algorithm>

#include "agent/tools/caption_tools.hpp"
#include "document/text.hpp"
#include "document/timeline.hpp"
#include "export/caption_file.hpp"

namespace editor {
namespace {

// What a text can have.
constexpr std::size_t kMaxLetters = 200;
constexpr int kMaxLines = 3;

}  // namespace

bool shorten_caption(std::string& text) {
  std::u32string letters = decode_utf8(text);
  const std::size_t before = letters.size();
  int lines = 1;
  for (std::size_t i = 0; i < letters.size(); ++i) {
    if (letters[i] == U'\n' && ++lines > kMaxLines) letters.resize(i);
  }
  if (letters.size() > kMaxLetters) {
    std::size_t end = kMaxLetters;
    while (end > 0 && !is_space(letters[end])) --end;
    letters.resize(end > 0 ? end : kMaxLetters);  // one long word, or a language without spaces
  }
  if (letters.size() == before) return false;
  text = strip(encode_utf8(letters));
  return true;
}

CaptionImport import_captions(const std::string& content, const ProjectDocument& document) {
  std::vector<Cue> cues = read_captions(content);
  CaptionImport result{.count = static_cast<int>(cues.size())};
  const Ms shortest = min_duration_ms(document);
  const rfl::Generic style = caption_style("plain", "bottom", document.settings);
  for (std::size_t first = 0; first < cues.size(); first += kMaxInRequest) {
    rfl::Generic::Array part;
    for (std::size_t i = first; i < std::min(first + kMaxInRequest, cues.size()); ++i) {
      Cue& cue = cues[i];
      if (shorten_caption(cue.text)) ++result.shortened;
      part.push_back(object({{"text", cue.text},
                             {"start_ms", cue.start_ms},
                             {"duration_ms", std::max(cue.end_ms - cue.start_ms, shortest)}}));
    }
    result.requests.push_back(
        request("add_captions",
                {{"captions", part}, {"style", style}, {"mode", first == 0 ? "replace" : "add"}}));
  }
  return result;
}

}  // namespace editor
