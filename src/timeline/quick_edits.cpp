#include "timeline/quick_edits.hpp"

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <span>
#include <utility>

#include "document/animation.hpp"
#include "document/generic.hpp"
#include "document/properties.hpp"
#include "document/shapes.hpp"
#include "document/text_style.hpp"
#include "document/transitions.hpp"
#include "playback/frames.hpp"

namespace editor {
namespace {

bool is_inside(const PlacedItem& item, Ms at) { return item.start() < at && at < item.end(); }

const Clip* before(const ProjectDocument& document, const PlacedItem& item) {
  if (!item.clip) return nullptr;
  const std::vector<Clip>& clips = *clips_of(*item.track);
  return clip_before(clips, static_cast<std::size_t>(item.clip - clips.data()),
                     min_duration_ms(document));
}

/// The style with every field, so that nothing of another one is left.
rfl::Generic whole_style(const TextStyle& style) {
  return object({{"font_size", raw(style.font_size)},
                 {"color", raw(style.color)},
                 {"position", style.position.value().name()},
                 {"background", raw(style.background)},
                 {"font", font_name(style)},
                 {"bold", is_bold(style)},
                 {"italic", is_italic(style)},
                 {"align", align_of(style)},
                 {"x_percent", x_percent(style)},
                 {"y_percent", y_percent(style)},
                 {"width_percent", width_percent(style).value_or(0)},
                 {"rotation_degrees", rotation_degrees(style)},
                 {"letter_spacing_percent", letter_spacing_percent(style)},
                 {"line_spacing_percent", line_spacing_percent(style)},
                 {"uppercase", is_uppercase(style)},
                 {"outline_percent", outline_percent(style)},
                 {"outline_color", outline_color(style)},
                 {"shadow_percent", shadow_percent(style)},
                 {"box_color", box_color(style)},
                 {"box_opacity_percent", box_opacity_percent(style)},
                 {"box_corner_percent", box_corner_percent(style)},
                 {"highlight_color", highlight_color(style).value_or("none")},
                 {"highlight_box_color", highlight_box_color(style).value_or("none")},
                 {"enter", enter_of(style)},
                 {"leave", leave_of(style)}});
}

/// The same for a shape, without what is animated on it or on the one that gets the style.
rfl::Generic whole_style(const ShapeItem& shape, const ShapeItem& target) {
  const ShapeStyle& style = shape.style;
  auto fields = object({{"x_percent", x_percent(style)},
                        {"y_percent", y_percent(style)},
                        {"width_percent", width_percent(style)},
                        {"height_percent", height_percent(style)},
                        {"rotation_degrees", rotation_degrees(style)},
                        {"opacity_percent", opacity_percent(style)},
                        {"color", color_of(style)},
                        {"second_color", second_color(style).value_or("none")},
                        {"gradient_degrees", gradient_degrees(style)},
                        {"corner_percent", corner_percent(style)},
                        {"outline_percent", outline_percent(style)},
                        {"outline_color", outline_color(style)},
                        {"filled", is_filled(style)},
                        {"reveal", reveal_of(style)}})
                    .to_object()
                    .value();
  rfl::Generic::Object kept;
  for (const auto& [name, value] : fields) {
    if (!keyframes_of(shape, name) && !keyframes_of(target, name)) kept[name] = value;
  }
  return rfl::Generic(std::move(kept));
}

Requests join_text_items(const std::vector<PlacedItem>& items) {
  constexpr std::size_t kMost = 20;  // of one `join_texts`
  const Track* track = items.front().track;
  if (items.size() > kMost || std::ranges::any_of(items, [&](const PlacedItem& item) {
        return !item.text || item.track != track;
      })) {
    return {};
  }
  std::vector<std::string> ids;
  if (items.size() == 1) {
    const std::vector<TextItem>& texts = *items_of(*track);
    if (items.front().text == texts.data()) return {};
    ids.push_back((items.front().text - 1)->id);
  }
  for (const PlacedItem& item : items) ids.push_back(item.id());
  return {request("join_texts", {{"text_ids", id_list(ids)}})};
}

}  // namespace

std::optional<PlacedItem> find_item(const ProjectDocument& document, const std::string& id) {
  for (const Track& track : document.tracks) {
    if (const std::vector<Clip>* clips = clips_of(track)) {
      const auto clip = std::ranges::find(*clips, id, &Clip::id);
      if (clip != clips->end()) return PlacedItem{.track = &track, .clip = &*clip};
    } else {
      const std::vector<TextItem>& items = *items_of(track);
      const auto text = std::ranges::find(items, id, &TextItem::id);
      if (text != items.end()) return PlacedItem{.track = &track, .text = &*text};
      const std::span<const ShapeItem> shapes = shapes_of(track);
      const auto shape = std::ranges::find(shapes, id, &ShapeItem::id);
      if (shape != shapes.end()) return PlacedItem{.track = &track, .shape = &*shape};
    }
  }
  return std::nullopt;
}

std::vector<PlacedItem> find_items(const ProjectDocument& document,
                                   const std::vector<std::string>& ids) {
  std::vector<PlacedItem> items;
  for (const std::string& id : ids) {
    if (const auto item = find_item(document, id)) items.push_back(*item);
  }
  return items;
}

std::vector<std::string> items_between(const ProjectDocument& document, const std::string& from,
                                       const std::string& to) {
  const auto first = find_item(document, from);
  const auto last = find_item(document, to);
  if (!first || !last || first->track != last->track) return {to};
  std::vector<std::pair<Ms, std::string>> items;
  const auto collect = [&](const auto& list) {
    for (const auto& item : list) items.emplace_back(item.timeline_start_ms, item.id);
  };
  if (first->clip) {
    collect(*clips_of(*first->track));
  } else {
    collect(*items_of(*first->track));
    collect(shapes_of(*first->track));
  }
  std::ranges::sort(items);
  std::vector<std::string> ids;
  bool inside = false;
  for (const auto& [start, id] : items) {
    const bool edge = id == from || id == to;
    if (edge || inside) ids.push_back(id);
    if (edge && from != to) inside = !inside;
  }
  return ids;
}

Requests delete_items(const std::vector<PlacedItem>& items, bool ripple) {
  std::vector<PlacedItem> ordered = items;
  std::ranges::stable_sort(ordered, std::ranges::greater(), &PlacedItem::start);
  Requests requests;
  for (const PlacedItem& item : ordered) {
    if (ripple && item.track != ordered.front().track) return {};
    requests.push_back(item.clip
                           ? request("delete_clip", {{"clip_id", item.id()}, {"ripple", ripple}})
                       : item.text ? request("delete_text", {{"text_id", item.id()}})
                                   : request("delete_shape", {{"shape_id", item.id()}}));
  }
  return requests;
}

Requests trim_to_playhead(const ProjectDocument& document, const EditContext& context,
                          const std::optional<PlacedItem>& selected, DragKind edge, Ms at) {
  const Track& main = main_track(document);
  const auto cut = [&](const PlacedItem& item) {
    return trim_to(document, context, *item.clip, edge, at, item.track == &main);
  };
  if (selected && selected->clip && is_inside(*selected, at)) return cut(*selected);
  for (const Clip& clip : *clips_of(main)) {
    const PlacedItem item{.track = &main, .clip = &clip};
    if (is_inside(item, at)) return cut(item);
  }
  return {};
}

Requests extend_to_playhead(const ProjectDocument& document, const EditContext& context,
                            const PlacedItem& item, Ms at) {
  if (!item.clip) return {};
  const bool start = std::abs(at - item.start()) < std::abs(at - item.end());
  return trim_to(document, context, *item.clip, start ? DragKind::trim_start : DragKind::trim_end,
                 at, false);
}

Requests split_all_tracks(const ProjectDocument& document, Ms at) {
  const Ms shortest = min_duration_ms(document);
  Requests requests;
  for (const Track& track : document.tracks) {
    const std::vector<Clip>* clips = clips_of(track);
    if (!clips || is_locked(track)) continue;
    for (const Clip& clip : *clips) {
      if (at - clip.timeline_start_ms < shortest || end_ms(clip) - at < shortest) continue;
      requests.push_back(request("split_clip", {{"clip_id", clip.id}, {"at_ms", at}}));
    }
  }
  return requests;
}

Requests split_text_at(const PlacedItem& item, Ms at) {
  if (!item.text || !is_inside(item, at)) return {};
  return {request("split_text", {{"text_id", item.id()}, {"at_ms", at}})};
}

Requests roll_to_playhead(const ProjectDocument& document, const PlacedItem& item, Ms at) {
  if (!item.clip) return {};
  const Clip* nearest = nullptr;
  for (const Clip& clip : *clips_of(*item.track)) {
    if (!before(document, {.track = item.track, .clip = &clip})) continue;
    if (!nearest ||
        std::abs(clip.timeline_start_ms - at) < std::abs(nearest->timeline_start_ms - at)) {
      nearest = &clip;
    }
  }
  if (!nearest || nearest->timeline_start_ms == at) return {};
  return {request(
      "roll_slip_slide",
      {{"clip_id", nearest->id}, {"mode", "roll"}, {"by_ms", at - nearest->timeline_start_ms}})};
}

Requests slip_by_frames(const ProjectDocument& document, const PlacedItem& item, int frames) {
  if (!item.clip || frames == 0) return {};
  const std::int64_t source = std::int64_t{10} * std::abs(frames) * speed_percent(*item.clip);
  const Ms by = std::max<Ms>(1, divide(source, fps_of(document)));
  return {request("roll_slip_slide",
                  {{"clip_id", item.id()}, {"mode", "slip"}, {"by_ms", frames < 0 ? -by : by}})};
}

Requests slide_by_frames(const ProjectDocument& document, const PlacedItem& item, int frames) {
  if (!item.clip) return {};
  const int fps = fps_of(document);
  const std::int64_t frame = project_frame(item.start(), fps) + frames;
  if (frame < 0) return {};
  // To the time of a frame: steps of a rounded frame would add up.
  const Ms by = frame_time(frame, fps) - item.start();
  if (by == 0) return {};
  return {request("roll_slip_slide", {{"clip_id", item.id()}, {"mode", "slide"}, {"by_ms", by}})};
}

std::vector<std::string> with_clip_before(const ProjectDocument& document,
                                          const std::vector<PlacedItem>& items) {
  std::vector<std::string> ids;
  for (const PlacedItem& item : items) {
    if (before(document, item)) ids.push_back(item.id());
  }
  return ids;
}

Requests join_items(const ProjectDocument& document, const std::vector<PlacedItem>& items) {
  if (!items.empty() && items.back().text) return join_text_items(items);
  std::vector<std::string> ids = with_clip_before(document, items);
  if (items.size() > 1) {
    std::erase_if(ids, [&](const std::string& id) {
      const Clip* previous = before(document, *find_item(document, id));
      return std::ranges::none_of(items,
                                  [&](const PlacedItem& item) { return item.clip == previous; });
    });
  }
  if (ids.empty()) return {};
  return {request("join_clips", {{"clip_ids", id_list(ids)}})};
}

Requests paste_properties(const PlacedItem& from, const std::vector<PlacedItem>& targets) {
  if (from.text) {
    std::vector<std::string> ids;
    for (const PlacedItem& target : targets) {
      if (target.text) ids.push_back(target.id());
    }
    return style_texts(ids, whole_style(from.text->style.value()));
  }
  if (from.shape) {
    Requests requests;
    for (const PlacedItem& target : targets) {
      if (!target.shape) continue;
      requests.push_back(
          request("update_shape",
                  {{"shape_id", target.id()}, {"style", whole_style(*from.shape, *target.shape)}}));
    }
    return requests;
  }
  const auto& animations = from.clip->animations.value();
  const bool only_volume =
      !animations || std::ranges::all_of(*animations, [](const Animation& animation) {
        return animation.property.name() == "volume_percent";
      });
  const bool from_audio = is_audio(*from.track);
  Requests requests;
  for (const bool to_audio : {false, true}) {
    std::vector<std::string> ids;
    for (const PlacedItem& target : targets) {
      if (target.clip && is_audio(*target.track) == to_audio) ids.push_back(target.id());
    }
    if (ids.empty()) continue;
    rfl::Generic::Array parts = {rfl::Generic("sound")};
    if (!from_audio && !to_audio) {
      for (const char* part : {"place", "look", "effects", "animation"}) {
        parts.push_back(rfl::Generic(part));
      }
    } else if (only_volume && (to_audio || animations)) {
      // Without animations of its own, a sound must not take away those of a picture.
      parts.push_back(rfl::Generic("animation"));
    }
    requests.push_back(
        request("copy_properties",
                {{"from_clip_id", from.id()}, {"clip_ids", id_list(ids)}, {"parts", parts}}));
  }
  return requests;
}

Requests style_texts(const std::vector<std::string>& ids, const rfl::Generic& style) {
  constexpr std::size_t kMost = 500;  // of one `set_text_style`
  Requests requests;
  for (std::size_t first = 0; first < ids.size(); first += kMost) {
    const auto begin = ids.begin() + static_cast<std::ptrdiff_t>(first);
    const auto end = ids.begin() + static_cast<std::ptrdiff_t>(std::min(first + kMost, ids.size()));
    requests.push_back(
        request("set_text_style", {{"text_ids", id_list({begin, end})}, {"style", style}}));
  }
  return requests;
}

rfl::Generic id_list(const std::vector<std::string>& ids) {
  return rfl::Generic(rfl::Generic::Array(ids.begin(), ids.end()));
}

}  // namespace editor
