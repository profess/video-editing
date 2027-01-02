#include "timeline/drag.hpp"

#include <algorithm>
#include <memory>
#include <span>
#include <utility>

#include "document/document_json.hpp"
#include "document/properties.hpp"
#include "document/time_map.hpp"
#include "operations/describe.hpp"

namespace editor {
namespace {

DragResult rejected(std::string reason) { return {.rejection = std::move(reason)}; }

/// Runs the operations on a copy.
DragResult preview(const ProjectDocument& document, const EditContext& context,
                   std::vector<OperationRequest> operations) {
  EditContext copy = context;
  copy.new_id = [count = std::make_shared<int>(0)] {
    return kPreviewId + std::to_string(++*count);
  };
  try {
    ProjectDocument after = apply_group(document, operations, copy).document;
    if (write_document(after) == write_document(document)) return {.preview = std::move(after)};
    return {.operations = std::move(operations), .preview = std::move(after)};
  } catch (const OperationError& error) {
    return rejected(plain_message(error));
  }
}

template <class Item, class ItemsOf>
std::pair<const Track*, const Item*> find(const ProjectDocument& document, const std::string& id,
                                          const ItemsOf& items_on) {
  for (const Track& track : document.tracks) {
    const std::span<const Item> items = items_on(track);
    const auto found = std::ranges::find(items, id, &Item::id);
    if (found != items.end()) return {&track, &*found};
  }
  return {nullptr, nullptr};
}

DragResult move(const ProjectDocument& document, const EditContext& context, const Clip& clip,
                const Track& source, Ms delta, const Destination& destination,
                const SnapContext& snap, bool overwrite) {
  if (std::holds_alternative<std::monostate>(destination)) {
    return rejected("Drop the clip on a media track.");
  }
  constexpr const char* kSameKind = "Clips can only move between tracks of the same kind.";
  const Ms drop =
      std::max<Ms>(0, snap_block(clip.timeline_start_ms + delta, duration_ms(clip), snap));
  OperationRequest move = request("move_clip", {{"clip_id", clip.id},
                                                {"timeline_start_ms", drop},
                                                {overwrite ? "overwrite" : "make_room", true}});
  auto fields = move.params.to_object().value();
  if (const auto* added = std::get_if<OnNewTrack>(&destination)) {
    if (added->kind != track_kind(source)) return rejected(kSameKind);
    fields["new_track"] = object({{"kind", added->kind}});
  } else {
    const Track* target = find_track(document, std::get<OnTrack>(destination).id);
    if (!target || track_kind(*target) != track_kind(source)) return rejected(kSameKind);
    if (is_locked(*target)) return rejected("The destination track is locked.");
    if (target != &source) fields["track_id"] = rfl::Generic(track_id(*target));
  }
  move.params = rfl::Generic(std::move(fields));
  return preview(document, context, {std::move(move)});
}

/// How the texts and the shapes of overlay tracks are called.
struct OverlayWords {
  const char* gone;
  const char* wrong_track;
  /// The operation that changes one, and its field for the id.
  const char* operation;
  const char* id;
};

template <class Item>
DragResult overlay_drag(const ProjectDocument& document, const EditContext& context,
                        const std::pair<const Track*, const Item*>& place,
                        const OverlayWords& words, DragKind kind, Ms delta,
                        const Destination& destination, const SnapContext& snap) {
  const auto [track, item] = place;
  if (!item) return rejected(words.gone);
  if (is_locked(*track)) return rejected("This track is locked.");
  const Ms shortest = min_duration_ms(document);
  Ms start = item->timeline_start_ms;
  Ms duration = item->duration_ms;
  if (kind == DragKind::move) {
    start = std::max<Ms>(0, snap_block(start + delta, duration, snap));
  } else if (kind == DragKind::trim_start) {
    start = std::min(std::max<Ms>(snap_edge(start + delta, snap), 0), end_ms(*item) - shortest);
    duration = end_ms(*item) - start;
  } else {
    duration = std::max(shortest, snap_edge(end_ms(*item) + delta, snap) - start);
  }
  const Track* target = track;
  if (kind == DragKind::move) {
    const auto* on = std::get_if<OnTrack>(&destination);
    target = on ? find_track(document, on->id) : nullptr;
    if (!target || !is_overlay(*target)) return rejected(words.wrong_track);
    if (is_locked(*target)) return rejected("The destination track is locked.");
  }
  if (start == item->timeline_start_ms && duration == item->duration_ms && target == track) {
    return {.preview = document};
  }
  rfl::Generic::Object params;
  params[words.id] = rfl::Generic(item->id);
  if (target != track) params["track_id"] = rfl::Generic(track_id(*target));
  if (start != item->timeline_start_ms) params["timeline_start_ms"] = rfl::Generic(start);
  if (duration != item->duration_ms) params["duration_ms"] = rfl::Generic(duration);
  return preview(document, context, {{words.operation, rfl::Generic(std::move(params))}});
}

/// For a clip with points: it can only get shorter, so an edge stops where it is now.
std::vector<OperationRequest> trim_points_to(const ProjectDocument& document, const Clip& clip,
                                             DragKind edge, Ms to, bool ripple) {
  const Ms least = min_duration_ms(document);
  const Ms start = clip.timeline_start_ms;
  const Ms end = end_ms(clip);
  if (edge == DragKind::trim_end) {
    to = std::min(std::max(to, start + least), end);
    if (to == end) return {};
    return {request("trim_clip", {{"clip_id", clip.id}, {"new_end_ms", to}, {"ripple", ripple}})};
  }
  to = std::max(std::min(to, end - least), start);
  if (to == start) return {};
  OperationRequest trim =
      request("trim_clip", {{"clip_id", clip.id}, {"new_start_ms", to}, {"ripple", ripple}});
  if (ripple) return {std::move(trim)};
  return {std::move(trim), request("move_clip", {{"clip_id", clip.id}, {"timeline_start_ms", to}})};
}

}  // namespace

std::vector<OperationRequest> trim_to(const ProjectDocument& document, const EditContext& context,
                                      const Clip& clip, DragKind edge, Ms to, bool ripple) {
  const int speed = speed_percent(clip);
  const Ms least = (min_duration_ms(document) * speed + 99) / 100;
  // How much of the file fills this time. Rounded down, so the edge never passes where it goes.
  const auto span = [&](Ms length) { return std::max(least, length * speed / 100); };
  // Checked first: `span` of an unchanged length can differ by a few ms.
  if (to == (edge == DragKind::trim_end ? end_ms(clip) : clip.timeline_start_ms)) return {};
  if (has_time_map(clip)) return trim_points_to(document, clip, edge, to, ripple);
  const AssetInfo* asset = find_asset(context.assets, clip.asset_id);
  const SourceLimits file = asset ? source_limits(*asset) : SourceLimits{0, clip.source_out_ms};
  if (edge == DragKind::trim_end) {
    const Ms out = std::min(clip.source_in_ms + span(to - clip.timeline_start_ms), file.most);
    if (out == clip.source_out_ms) return {};
    return {
        request("trim_clip", {{"clip_id", clip.id}, {"source_out_ms", out}, {"ripple", ripple}})};
  }
  const Ms in = std::max(file.least, clip.source_out_ms - span(end_ms(clip) - to));
  if (in == clip.source_in_ms) return {};
  if (ripple) {
    return {request("trim_clip", {{"clip_id", clip.id}, {"source_in_ms", in}, {"ripple", true}})};
  }
  // The right edge stays. In this order no step in between overlaps the neighbours.
  const Ms moved = duration_ms(clip) - timeline_length(clip.source_out_ms - in, speed);
  OperationRequest trim = request("trim_clip", {{"clip_id", clip.id}, {"source_in_ms", in}});
  OperationRequest shift = request(
      "move_clip", {{"clip_id", clip.id}, {"timeline_start_ms", clip.timeline_start_ms + moved}});
  if (moved > 0) return {std::move(trim), std::move(shift)};
  return {std::move(shift), std::move(trim)};
}

DragResult clip_drag(const ProjectDocument& document, const EditContext& context,
                     const std::string& clip_id, DragKind kind, Ms delta, bool ripple,
                     const Destination& destination, const SnapContext& snap, bool overwrite) {
  const auto [track, clip] = find<Clip>(document, clip_id, [](const Track& t) {
    const auto* clips = clips_of(t);
    return clips ? std::span(*clips) : std::span<const Clip>();
  });
  if (!clip) return rejected("The clip is gone.");
  if (is_locked(*track)) return rejected("This track is locked.");
  if (kind == DragKind::move) {
    return move(document, context, *clip, *track, delta, destination, snap, overwrite);
  }
  Ms to = 0;
  if (kind == DragKind::trim_end) {
    to = snap_edge(end_ms(*clip) + delta, snap);
  } else {
    to = snap_edge(clip->timeline_start_ms + delta, snap);
    if (!ripple) to = std::max<Ms>(to, 0);
  }
  std::vector<OperationRequest> trim = trim_to(document, context, *clip, kind, to, ripple);
  if (trim.empty()) return {.preview = document};
  return preview(document, context, std::move(trim));
}

DragResult text_drag(const ProjectDocument& document, const EditContext& context,
                     const std::string& text_id, DragKind kind, Ms delta,
                     const Destination& destination, const SnapContext& snap) {
  return overlay_drag(
      document, context,
      find<TextItem>(document, text_id,
                     [](const Track& t) {
                       const auto* items = items_of(t);
                       return items ? std::span(*items) : std::span<const TextItem>();
                     }),
      {"The text is gone.", "Text can only move to an overlay track.", "update_text", "text_id"},
      kind, delta, destination, snap);
}

DragResult shape_drag(const ProjectDocument& document, const EditContext& context,
                      const std::string& shape_id, DragKind kind, Ms delta,
                      const Destination& destination, const SnapContext& snap) {
  return overlay_drag(
      document, context,
      find<ShapeItem>(document, shape_id, [](const Track& t) { return shapes_of(t); }),
      {"The shape is gone.", "Shapes can only move to an overlay track.", "update_shape",
       "shape_id"},
      kind, delta, destination, snap);
}

DragResult media_drop(const ProjectDocument& document, const EditContext& context,
                      const std::string& asset_id, Ms at, const Destination& destination,
                      const SnapContext& snap, bool overwrite) {
  const AssetInfo* asset = find_asset(context.assets, asset_id);
  if (!asset) return rejected("The file is gone.");
  std::string kind;
  std::pair<std::string, rfl::Generic> place;
  if (const auto* added = std::get_if<OnNewTrack>(&destination)) {
    kind = added->kind;
    place = {"new_track", object({{"kind", kind}})};
  } else if (const auto* on = std::get_if<OnTrack>(&destination)) {
    const Track* track = find_track(document, on->id);
    if (!track) return rejected("The track is gone.");
    if (is_locked(*track)) return rejected("This track is locked.");
    kind = track_kind(*track);
    place = {"track_id", rfl::Generic(on->id)};
  } else {
    return rejected("Drop the file on a media track.");
  }
  if (kind == "overlay") return rejected("Media can’t go on an overlay track.");
  if (kind == "video" && !asset->has_video) {
    return rejected("Audio-only files can’t go on a video track.");
  }
  if (kind == "audio" && !asset->has_audio) return rejected("This file has no sound.");
  const Ms start = std::max<Ms>(0, snap_block(at, asset->duration_ms, snap));
  return preview(document, context,
                 {request("add_clip", {{"asset_id", asset_id},
                                       {"timeline_start_ms", start},
                                       {overwrite ? "overwrite" : "make_room", true},
                                       place})});
}

}  // namespace editor
