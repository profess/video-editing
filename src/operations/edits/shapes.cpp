// Shapes on overlay tracks: backgrounds, bars, boxes and arrows (plan 24 §4.6).
#include "document/shapes.hpp"

#include "document/animation.hpp"
#include "operations/edits/tracks.hpp"
#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"
#include "operations/support/text_common.hpp"

namespace editor {
namespace {

using rfl::DefaultVal;
using rfl::Description;

/// Style fields to set; omitted ones stay as they are.
struct ShapeStylePatch {
  using ColorOrNone = rfl::Pattern<R"(^(#[0-9A-Fa-f]{6}|none)$)", "ColorOrNone">;

  ShapeX x_percent;
  ShapeY y_percent;
  ShapeWidth width_percent;
  ShapeHeight height_percent;
  ShapeRotation rotation_degrees;
  ShapeOpacity opacity_percent;
  ShapeColor color;
  Description<"Then a gradient goes from `color` to this one; \"none\" removes it.",
              std::optional<ColorOrNone>>
      second_color;
  GradientDegrees gradient_degrees;
  CornerPercent corner_percent;
  ShapeOutline outline_percent;
  Description<"#RRGGBB; gives a shape without an outline one of 1 percent.", std::optional<Color>>
      outline_color;
  Description<"false: only the outline, of 1 percent if there is none; default true.",
              std::optional<bool>>
      filled;
  ShapeReveal reveal;

  bool empty() const;
  void apply_to(ShapeItem& item) const;
};

/// Every pair of a field of the patch and the one of the style that take the same values.
void same_fields(const ShapeStylePatch& patch, ShapeStyle& style, const auto& each) {
  each(patch.x_percent, style.x_percent);
  each(patch.y_percent, style.y_percent);
  each(patch.width_percent, style.width_percent);
  each(patch.height_percent, style.height_percent);
  each(patch.rotation_degrees, style.rotation_degrees);
  each(patch.opacity_percent, style.opacity_percent);
  each(patch.color, style.color);
  each(patch.gradient_degrees, style.gradient_degrees);
  each(patch.corner_percent, style.corner_percent);
  each(patch.outline_percent, style.outline_percent);
  each(patch.reveal, style.reveal);
}

bool ShapeStylePatch::empty() const {
  bool any = second_color.value() || outline_color.value() || filled.value();
  ShapeStyle unused;
  same_fields(*this, unused,
              [&](const auto& given, const auto&) { any = any || given.value().has_value(); });
  return !any;
}

/// A constant value ends the animation of its property.
void ShapeStylePatch::apply_to(ShapeItem& item) const {
  ShapeStyle& style = item.style;
  same_fields(*this, style, [](const auto& given, auto& field) {
    if (given.value()) field = given;
  });
  if (const auto& color = second_color.value()) {
    style.second_color =
        color->value() == "none" ? std::optional<Color>() : std::optional(Color(color->value()));
  }
  if (outline_color.value()) style.outline_color = outline_color.value();
  if (filled.value()) style.filled = filled.value();
  // Without one, nothing would be seen of an outline's colour, or of a shape that isn't filled.
  const bool needs_outline = outline_color.value() || filled.value() == false;
  if (needs_outline && !outline_percent.value() && editor::outline_percent(style) == 0) {
    style.outline_percent = std::optional(DecimalBetween<0, 20>(1.0));
  }
  const auto end_animation = [&](const auto& given, const char* property) {
    if (given.value()) set_keyframes(item.animations, property, {});
  };
  end_animation(x_percent, "x_percent");
  end_animation(y_percent, "y_percent");
  end_animation(opacity_percent, "opacity_percent");
  style = normal(std::move(style));
}

// --- add_shape ---

struct AddShapeParams {
  ShapeKind shape;
  Description<"When the shape appears (ms).", Ms> timeline_start_ms;
  Description<"How long it is shown (ms).", Ms> duration_ms;
  DefaultVal<Description<"Optional styling.", ShapeStylePatch>> style;
  Description<
      "Overlay track to add it to. Omit for the topmost one, or a new one if there is none.",
      std::optional<std::string>>
      track_id;
  DefaultVal<Description<
      "For a background: put it on a new track below everything else. Not with track_id.", bool>>
      new_track_below;

  void check(const std::string& op) const {
    if (!raw(new_track_below) || !track_id.value()) return;
    throw OperationError(op, "params_invalid", "give track_id or new_track_below, not both",
                         "track_id");
  }
};

CreatedIds add_shape(ProjectDocument& document, const AddShapeParams& p,
                     const EditContext& context) {
  const std::string op = "add_shape";
  check_not_negative(op, p.timeline_start_ms.value(), "timeline_start_ms");
  check_min_duration(document, op, p.duration_ms.value(), "duration_ms");
  CreatedIds created;
  std::optional<std::string> to = p.track_id.value();
  if (raw(p.new_track_below)) {
    to = insert_track(document, op, {.kind = "overlay", .index = 0}, context);
    created.push_back(*to);
  } else if (!to && !usual_overlay_track(document)) {
    to = insert_track(document, op, {.kind = "overlay"}, context);
    created.push_back(*to);
  }
  Track& track = overlay_track_for(document, op, to);
  check_not_captions(op, track);
  check_unlocked(op, track);
  ShapeItem item{.id = context.new_id(),
                 .shape = p.shape,
                 .timeline_start_ms = p.timeline_start_ms.value(),
                 .duration_ms = p.duration_ms.value(),
                 .style = {}};
  p.style.value().value().apply_to(item);
  created.push_back(item.id);
  shape_list(track).push_back(std::move(item));
  return created;
}

// --- update_shape ---

struct UpdateShapeParams {
  Description<"Id of the shape to change.", std::string> shape_id;
  std::optional<ShapeKind> shape;
  Description<"New start time (ms).", std::optional<Ms>> timeline_start_ms;
  Description<"New duration (ms).", std::optional<Ms>> duration_ms;
  Description<"Destination overlay track.", std::optional<std::string>> track_id;
  Description<"Style fields to change; omitted ones stay as they are.",
              std::optional<ShapeStylePatch>>
      style;
};

CreatedIds update_shape(ProjectDocument& document, const UpdateShapeParams& p, const EditContext&) {
  const std::string op = "update_shape";
  auto [source, found] = find_shape(document, op, p.shape_id.value());
  check_unlocked(op, source);
  const auto& style = p.style.value();
  if (!p.shape && !p.timeline_start_ms.value() && !p.duration_ms.value() && !p.track_id.value() &&
      (!style || style->empty())) {
    throw OperationError(op, "nothing_to_change", "give at least one field to change");
  }
  ShapeItem* item = &found;
  if (const auto& destination = p.track_id.value();
      destination && *destination != track_id(source)) {
    Track& target = overlay_track_for(document, op, *destination);
    check_not_captions(op, target);
    check_unlocked(op, target);
    shape_list(target).push_back(take(shape_list(source), p.shape_id.value()));
    item = &shape_list(target).back();
  }
  if (p.shape) item->shape = *p.shape;
  if (const auto& start = p.timeline_start_ms.value()) {
    check_not_negative(op, *start, "timeline_start_ms");
    item->timeline_start_ms = *start;
  }
  if (const auto& duration = p.duration_ms.value()) {
    check_min_duration(document, op, *duration, "duration_ms");
    item->duration_ms = *duration;
  }
  if (style) style->apply_to(*item);
  return {};
}

// --- delete_shape ---

struct DeleteShapeParams {
  Description<"Id of the shape to delete.", std::string> shape_id;
};

CreatedIds delete_shape(ProjectDocument& document, const DeleteShapeParams& p, const EditContext&) {
  const std::string op = "delete_shape";
  Track& track = find_shape(document, op, p.shape_id.value()).track;
  check_unlocked(op, track);
  take(shape_list(track), p.shape_id.value());
  return {};
}

}  // namespace

OperationSpec add_shape_spec() {
  return edit_spec<AddShapeParams>(
      "add_shape",
      "Add a rectangle, ellipse, triangle, star or arrow (it points right) from timeline_start_ms "
      "for duration_ms: a background, a bar, a box around something. Shapes lie below the texts "
      "of their track and may overlap. Returns its id, after that of the track if it made one.",
      add_shape);
}

OperationSpec update_shape_spec() {
  return edit_spec<UpdateShapeParams>(
      "update_shape",
      "Change a shape: what it is, its times, track or style. Only the given fields change. A "
      "place or opacity given here ends the animation of it.",
      update_shape);
}

OperationSpec delete_shape_spec() {
  return edit_spec<DeleteShapeParams>("delete_shape", "Remove a shape.", delete_shape);
}

}  // namespace editor
