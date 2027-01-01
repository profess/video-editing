#include "document/timeline.hpp"

#include <algorithm>
#include <stdexcept>
#include <tuple>

namespace editor {

const AssetInfo* find_asset(const std::vector<AssetInfo>& assets, std::string_view id) {
  const auto found = std::find_if(assets.begin(), assets.end(),
                                  [&](const AssetInfo& asset) { return asset.id == id; });
  return found == assets.end() ? nullptr : &*found;
}

SourceLimits source_limits(const AssetInfo& asset) {
  if (asset.is_still) return {-kStillReachMs, kStillReachMs};
  return {0, asset.duration_ms};
}

const std::string& track_id(const Track& track) {
  return track.visit([](const auto& t) -> const std::string& { return t.id; });
}

const std::string& track_name(const Track& track) {
  return track.visit([](const auto& t) -> const std::string& { return t.name.value(); });
}

std::string track_kind(const Track& track) {
  return track.visit([](const auto& t) { return t.kind.name(); });
}

bool is_locked(const Track& track) {
  return track.visit([](const auto& t) { return t.locked.value().value(); });
}

bool is_muted(const Track& track) {
  return track.visit([](const auto& t) {
    if constexpr (requires { t.muted; }) return t.muted.value().value();
    return false;
  });
}

bool is_sync_locked(const Track& track) {
  return track.visit([](const auto& t) { return t.sync_lock.value().value(); });
}

std::vector<Clip>* clips_of(Track& track) {
  return track.visit([](auto& t) -> std::vector<Clip>* {
    if constexpr (requires { t.clips; }) {
      return &t.clips.value();
    } else {
      return nullptr;
    }
  });
}

const std::vector<Clip>* clips_of(const Track& track) {
  return clips_of(const_cast<Track&>(track));
}

std::vector<TextItem>* items_of(Track& track) {
  return track.visit([](auto& t) -> std::vector<TextItem>* {
    if constexpr (requires { t.items; }) {
      return &t.items.value();
    } else {
      return nullptr;
    }
  });
}

const std::vector<TextItem>* items_of(const Track& track) {
  return items_of(const_cast<Track&>(track));
}

std::span<ShapeItem> shapes_of(Track& track) {
  auto* overlay = rfl::get_if<OverlayTrack>(&track.variant());
  if (!overlay || !overlay->shapes.value()) return {};
  return *overlay->shapes.value();
}

std::span<const ShapeItem> shapes_of(const Track& track) {
  return shapes_of(const_cast<Track&>(track));
}

std::vector<ShapeItem>& shape_list(Track& track) {
  auto* overlay = rfl::get_if<OverlayTrack>(&track.variant());
  if (!overlay) throw std::logic_error("only overlay tracks have shapes");
  auto& shapes = overlay->shapes.value();
  if (!shapes) shapes.emplace();
  return *shapes;
}

bool is_video(const Track& track) { return rfl::holds_alternative<VideoTrack>(track.variant()); }

bool is_audio(const Track& track) { return rfl::holds_alternative<AudioTrack>(track.variant()); }

bool is_overlay(const Track& track) {
  return rfl::holds_alternative<OverlayTrack>(track.variant());
}

bool is_caption_track(const Track& track) {
  const auto* overlay = rfl::get_if<OverlayTrack>(&track.variant());
  return overlay && overlay->captions.value().value_or(false);
}

const Track* caption_track(const ProjectDocument& document) {
  const auto found = std::ranges::find_if(document.tracks, is_caption_track);
  return found == document.tracks.end() ? nullptr : &*found;
}

const Track* usual_overlay_track(const ProjectDocument& document) {
  const Track* main = &main_track(document);
  for (auto track = document.tracks.rbegin(); track != document.tracks.rend(); ++track) {
    if (&*track == main) return nullptr;
    if (is_overlay(*track) && !is_caption_track(*track)) return &*track;
  }
  return nullptr;
}

Track* find_track(ProjectDocument& document, std::string_view id) {
  const auto found = std::find_if(document.tracks.begin(), document.tracks.end(),
                                  [&](const Track& track) { return track_id(track) == id; });
  return found == document.tracks.end() ? nullptr : &*found;
}

const Track* find_track(const ProjectDocument& document, std::string_view id) {
  return find_track(const_cast<ProjectDocument&>(document), id);
}

Track& main_track(ProjectDocument& document) {
  const auto found = std::find_if(document.tracks.begin(), document.tracks.end(), is_video);
  if (found == document.tracks.end()) throw std::logic_error("document has no video track");
  return *found;
}

const Track& main_track(const ProjectDocument& document) {
  return main_track(const_cast<ProjectDocument&>(document));
}

Ms min_duration_ms(const ProjectDocument& document) {
  const Ms fps = document.settings.fps.value().value();
  return (1000 + fps - 1) / fps;
}

Ms duration_ms(const ProjectDocument& document) {
  Ms end = 0;
  for (const Track& track : document.tracks) {
    if (const auto* clips = clips_of(track)) {
      for (const Clip& clip : *clips) end = std::max(end, end_ms(clip));
    } else {
      for (const TextItem& item : *items_of(track)) end = std::max(end, end_ms(item));
      for (const ShapeItem& shape : shapes_of(track)) end = std::max(end, end_ms(shape));
    }
  }
  return end;
}

void sort_items(ProjectDocument& document) {
  const auto by_start = [](const auto& a, const auto& b) {
    return std::tie(a.timeline_start_ms, a.id) < std::tie(b.timeline_start_ms, b.id);
  };
  for (Track& track : document.tracks) {
    if (auto* clips = clips_of(track)) {
      std::stable_sort(clips->begin(), clips->end(), by_start);
    } else {
      auto* items = items_of(track);
      std::stable_sort(items->begin(), items->end(), by_start);
      auto& shapes = rfl::get_if<OverlayTrack>(&track.variant())->shapes.value();
      if (!shapes) continue;
      std::stable_sort(shapes->begin(), shapes->end(), by_start);
      if (shapes->empty()) shapes.reset();
    }
  }
}

std::size_t character_count(std::string_view text) {
  return static_cast<std::size_t>(std::count_if(text.begin(), text.end(), [](char byte) {
    return (static_cast<unsigned char>(byte) & 0xC0) != 0x80;
  }));
}

}  // namespace editor
