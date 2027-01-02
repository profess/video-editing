#include "export/caption_file.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <optional>
#include <regex>
#include <set>
#include <stdexcept>
#include <string_view>
#include <utility>

#include "document/text.hpp"

namespace editor {
namespace {

std::string timestamp(Ms ms, char point) {
  std::array<char, 40> text{};
  std::snprintf(text.data(), text.size(), "%02lld:%02lld:%02lld%c%03lld",
                static_cast<long long>(ms / 3'600'000), static_cast<long long>(ms / 60'000 % 60),
                static_cast<long long>(ms / 1000 % 60), point, static_cast<long long>(ms % 1000));
  return text.data();
}

std::vector<std::string> lines_of(const std::string& text) {
  std::vector<std::string> lines(1);
  for (const char c : text) {
    if (c == '\n') {
      lines.emplace_back();
    } else {
      lines.back() += c;
    }
  }
  return lines;
}

/// The lines that aren't empty, each with a line break.
std::string block(const std::string& text) {
  std::string out;
  for (const std::string& line : lines_of(text)) {
    if (!strip(line).empty()) out += line + "\n";
  }
  return out;
}

void replace_all(std::string& text, std::string_view from, std::string_view to) {
  for (std::size_t at = 0; (at = text.find(from, at)) != text.npos; at += to.size()) {
    text.replace(at, from.size(), to);
  }
}

bool is_utf8(std::string_view text) {
  for (std::size_t i = 0; i < text.size();) {
    const auto lead = static_cast<unsigned char>(text[i]);
    const std::size_t more = lead < 0x80                   ? 0
                             : lead >= 0xC2 && lead < 0xE0 ? 1
                             : lead >= 0xE0 && lead < 0xF0 ? 2
                             : lead >= 0xF0 && lead < 0xF5 ? 3
                                                           : text.size();
    if (i + more >= text.size()) return false;
    for (std::size_t k = 1; k <= more; ++k) {
      if ((static_cast<unsigned char>(text[i + k]) & 0xC0) != 0x80) return false;
    }
    i += more + 1;
  }
  return true;
}

/// What old Windows programs write.
std::string from_windows_1252(std::string_view text) {
  // 0x80 to 0x9F; the rest are the same numbers in Unicode.
  constexpr std::u32string_view special =
      U"\u20AC\u0081\u201A\u0192\u201E\u2026\u2020\u2021\u02C6\u2030\u0160\u2039\u0152\u008D\u017D"
      U"\u008F\u0090\u2018\u2019\u201C\u201D\u2022\u2013\u2014\u02DC\u2122\u0161\u203A\u0153\u009D"
      U"\u017E\u0178";
  std::u32string out;
  for (const char c : text) {
    const auto byte = static_cast<unsigned char>(c);
    out += byte >= 0x80 && byte < 0xA0 ? special[byte - 0x80] : static_cast<char32_t>(byte);
  }
  return encode_utf8(out);
}

struct Times {
  Ms start = 0;
  Ms end = 0;
};

/// "00:00:01,000 --> 00:00:02.5 align:left"
std::optional<Times> times_of(const std::string& line) {
  if (line.find("-->") == line.npos) return std::nullopt;
  static const std::regex form(
      R"(^\s*(?:(\d{1,4}):)?(\d{1,2}):(\d{1,2})(?:[.,](\d{1,3}))?\s*-->\s*(?:(\d{1,4}):)?(\d{1,2}):(\d{1,2})(?:[.,](\d{1,3}))?(?:\s.*)?$)");
  std::smatch match;
  if (!std::regex_match(line, match, form)) return std::nullopt;
  const auto number = [&](std::size_t i) { return match[i].matched ? std::stoll(match[i]) : 0; };
  const auto time = [&](std::size_t i) {
    std::string part = match[i + 3];
    part.resize(3, '0');  // ".5" is half a second
    return ((number(i) * 60 + number(i + 1)) * 60 + number(i + 2)) * 1000 + std::stoll(part);
  };
  return Times{.start = time(1), .end = time(5)};
}

bool is_number(const std::string& line) {
  return !line.empty() && line.find_first_not_of("0123456789") == line.npos;
}

/// Without formatting. Only WebVTT has entities such as "&lt;".
std::string plain(std::string text, bool vtt) {
  static const std::regex tags(R"(</?[A-Za-z0-9][^<>]*>|\{\\[^}]*\})");
  text = std::regex_replace(text, tags, "");
  if (vtt) {
    for (const auto& [entity, letter] :
         {std::pair{"&lt;", "<"}, {"&gt;", ">"}, {"&nbsp;", " "}, {"&lrm;", ""}, {"&rlm;", ""}}) {
      replace_all(text, entity, letter);
    }
    replace_all(text, "&amp;", "&");  // last, or "&amp;lt;" would become "<"
  }
  return strip(text);
}

}  // namespace

std::vector<Cue> cues_of(const Track& track, Ms from, Ms to) {
  std::vector<Cue> cues;
  const std::vector<TextItem>* items = items_of(track);
  if (!items) return cues;
  for (const TextItem& item : *items) {
    const Ms start = std::max(item.timeline_start_ms, from);
    const Ms end = std::min(end_ms(item), to);
    if (start < end) cues.push_back({start - from, end - from, item.text});
  }
  return cues;
}

std::vector<Cue> without_overlaps(const std::vector<Cue>& cues) {
  std::set<Ms> edges;
  for (const Cue& cue : cues) {
    edges.insert(cue.start_ms);
    edges.insert(cue.end_ms);
  }
  std::vector<Cue> pieces;
  std::optional<Ms> from;
  for (const Ms to : edges) {
    if (from) {
      Cue piece{*from, to, ""};
      for (const Cue& cue : cues) {
        if (cue.start_ms >= to) break;  // in order of their starts
        if (cue.end_ms > *from) piece.text += (piece.text.empty() ? "" : "\n") + cue.text;
      }
      if (!piece.text.empty()) pieces.push_back(std::move(piece));
    }
    from = to;
  }
  return pieces;
}

std::string to_srt(const std::vector<Cue>& cues) {
  std::string out;
  int number = 0;
  for (const Cue& cue : cues) {
    if (number > 0) out += "\n";
    out += std::to_string(++number) + "\n" + timestamp(cue.start_ms, ',') + " --> " +
           timestamp(cue.end_ms, ',') + "\n" + block(cue.text);
  }
  return out;
}

std::string to_vtt(const std::vector<Cue>& cues) {
  std::string out = "WEBVTT\n";
  for (const Cue& cue : cues) {
    std::string text = cue.text;
    replace_all(text, "&", "&amp;");
    replace_all(text, "<", "&lt;");
    replace_all(text, ">", "&gt;");
    out += "\n" + timestamp(cue.start_ms, '.') + " --> " + timestamp(cue.end_ms, '.') + "\n" +
           block(text);
  }
  return out;
}

std::vector<Cue> read_captions(const std::string& content) {
  std::string text = is_utf8(content) ? content : from_windows_1252(content);
  if (text.starts_with("\xEF\xBB\xBF")) text.erase(0, 3);
  replace_all(text, "\r\n", "\n");
  replace_all(text, "\r", "\n");
  const bool vtt = text.starts_with("WEBVTT");

  std::vector<Cue> cues;
  bool any = false;
  bool in_cue = false;
  bool in_note = false;  // also a style sheet: until the next empty line
  std::string last;
  for (const std::string& line : lines_of(text)) {
    if (strip(line).empty()) {
      in_cue = in_note = false;
      last.clear();
      continue;
    }
    if (vtt && !in_cue && last.empty() &&
        (line.starts_with("NOTE") || line.starts_with("STYLE") || line.starts_with("REGION"))) {
      in_note = true;
    }
    if (in_note) continue;
    if (const auto times = times_of(line)) {
      // Some files have no empty line between cues; then the number was taken for a text.
      if (in_cue && is_number(strip(last))) {
        std::string& before = cues.back().text;
        before.resize(before.size() - last.size() - 1);
      }
      cues.push_back({times->start, times->end, ""});
      any = in_cue = true;
    } else if (in_cue) {
      cues.back().text += line + "\n";
    }
    last = line;
  }
  if (!any) throw std::runtime_error("This is not a caption file.");
  for (Cue& cue : cues) cue.text = plain(std::move(cue.text), vtt);
  std::erase_if(cues,
                [](const Cue& cue) { return cue.text.empty() || cue.end_ms <= cue.start_ms; });
  return cues;
}

}  // namespace editor
