#include "document/notation.hpp"

#include <algorithm>
#include <cstdio>
#include <string_view>
#include <vector>

#include "document/properties.hpp"
#include "document/time_map.hpp"
#include "document/timeline.hpp"

namespace editor {
namespace {

/// Milliseconds as seconds: 10000 -> "10s", 10500 -> "10.5s", 16 -> "0.016s".
std::string format_time(Ms ms) {
  const std::string sign = ms < 0 ? "-" : "";
  const Ms size = ms < 0 ? -ms : ms;
  std::string text = sign + std::to_string(size / 1000);
  if (const Ms fraction = size % 1000; fraction != 0) {
    std::string digits = std::to_string(1000 + fraction).substr(1);
    digits.erase(digits.find_last_not_of('0') + 1);
    text += "." + digits;
  }
  return text + "s";
}

/// Text as a JSON string, leaving non-ASCII characters as they are.
std::string json_text(std::string_view text) {
  std::string out = "\"";
  for (const char c : text) {
    switch (c) {
      case '"':
        out += "\\\"";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      case '\b':
        out += "\\b";
        break;
      case '\f':
        out += "\\f";
        break;
      default:
        if (static_cast<unsigned char>(c) < 0x20) {
          char escape[7];
          std::snprintf(escape, sizeof escape, "\\u%04x", static_cast<unsigned>(c));
          out += escape;
        } else {
          out += c;
        }
    }
  }
  return out + "\"";
}

std::string format_clips(const std::vector<Clip>& clips) {
  std::string out;
  Ms cursor = 0;
  for (const Clip& clip : clips) {
    if (clip.timeline_start_ms > cursor) {
      out += " [gap " + format_time(cursor) + "-" + format_time(clip.timeline_start_ms) + "]";
    }
    out += " [" + clip.id + " " + format_time(clip.timeline_start_ms) + "-" +
           format_time(end_ms(clip)) + " " + clip.asset_id + "@" + format_time(clip.source_in_ms);
    if (has_time_map(clip)) {
      out += " " + time_kind(clip);
    } else if (const int speed = speed_percent(clip); speed != 100) {
      out += " " + std::to_string(speed) + "%";
    }
    out += "]";
    cursor = end_ms(clip);
  }
  return out;
}

std::string format_items(const Track& track) {
  std::string out;
  for (const ShapeItem& shape : shapes_of(track)) {
    out += " [" + shape.id + " " + format_time(shape.timeline_start_ms) + "-" +
           format_time(end_ms(shape)) + " " + shape.shape.name() + "]";
  }
  for (const TextItem& item : *items_of(track)) {
    out += " [" + item.id + " " + format_time(item.timeline_start_ms) + "-" +
           format_time(end_ms(item)) + " " + json_text(item.text) + " " +
           item.style.value().position.value().name() + "]";
  }
  return out;
}

/// Hundreds of captions as one entry.
std::string format_captions(const std::vector<TextItem>& items) {
  if (items.empty()) return "";
  Ms end = 0;
  for (const TextItem& item : items) end = std::max(end, end_ms(item));
  return " [" + std::to_string(items.size()) + (items.size() == 1 ? " caption " : " captions ") +
         format_time(items.front().timeline_start_ms) + "-" + format_time(end) + "]";
}

}  // namespace

std::string format_track(const Track& track) {
  const auto* clips = clips_of(track);
  const std::string out = clips ? format_clips(*clips) : format_items(track);
  return out.empty() ? out : out.substr(1);
}

std::string format_timeline(const ProjectDocument& document) {
  std::string out;
  for (const Track& track : document.tracks) {
    if (!out.empty()) out += "\n";
    out += track_id(track) + ":";
    if (is_caption_track(track)) {
      out += format_captions(*items_of(track));
    } else if (const std::string items = format_track(track); !items.empty()) {
      out += " " + items;
    }
  }
  return out;
}

}  // namespace editor
