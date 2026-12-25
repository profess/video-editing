// Which pictures and texts belong on the screen at a frame (port of compositor/src/scene.ts).
#pragma once

#include <map>
#include <set>
#include <string>
#include <variant>
#include <vector>

#include "planner/frames.hpp"

namespace editor {

struct Rect {
  int x = 0;
  int y = 0;
  int width = 0;
  int height = 0;
  bool operator==(const Rect&) const = default;
};

/// Fits a picture into the canvas with its shape kept, centred, in whole pixels.
Rect contain_rect(int width, int height, int canvas_width, int canvas_height);

/// What the planner needs to know about a media file.
struct SourceFacts {
  Rate rate;
  std::int64_t frame_count = 0;
  int width = 0;
  int height = 0;
  bool has_video = false;
  bool has_audio = false;
};
using Facts = std::map<std::string, SourceFacts>;

Facts facts_of(const std::vector<AssetInfo>& assets);

struct VideoLayer {
  std::string clip_id;
  std::string asset_id;
  std::int64_t source_frame = 0;
  Rect rect;
};
struct TextLayer {
  std::string item_id;
  std::string text;
  TextStyle style;
};
using SceneLayer = std::variant<VideoLayer, TextLayer>;

/// The file's frame shown at project frame `frame`. The clip's first frame shows its in point.
std::int64_t source_frame(const Clip& clip, std::int64_t frame, int fps, const SourceFacts& facts);

/// The visible layers, bottom to top. Throws std::out_of_range for an asset without facts.
std::vector<SceneLayer> scene_at(const ProjectDocument& document, std::int64_t frame,
                                 const Facts& facts);

/// The document with only the solo tracks, or as it is if there are none.
ProjectDocument with_solo(const ProjectDocument& document, const std::set<std::string>& solo);

}  // namespace editor
