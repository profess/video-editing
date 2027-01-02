// Values that change over time. Times come in on the timeline and are stored as `Animation` says.
#include <algorithm>
#include <map>

#include "document/animation.hpp"
#include "document/properties.hpp"
#include "document/shapes.hpp"
#include "document/time_map.hpp"
#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"

namespace editor {
namespace {

using rfl::DefaultVal;
using rfl::Description;

constexpr const char* kOp = "set_keyframes";
constexpr std::size_t kMost = 64;

struct NewKeyframe {
  Description<"Timeline time (ms), inside the item; its start and end are allowed.", Ms> at_ms;
  Description<"The value at this time, a whole number.", int> value;
  DefaultVal<Description<"How the value moves on to the next keyframe. hold jumps there.", Easing>>
      easing;
};

struct SetKeyframesParams {
  Description<"Id of the clip, text or shape.", std::string> item_id;
  Description<
      "What changes over time. Clips on video tracks: all; clips on audio tracks: "
      "volume_percent; texts: opacity_percent and scale_percent; shapes: all but volume_percent.",
      AnimatedProperty>
      property;
  using List = rfl::Validator<std::vector<NewKeyframe>, rfl::Size<rfl::Maximum<kMost>>>;
  Description<"In order of time. An empty list with mode replace removes the animation.", List>
      keyframes;
  using Mode = rfl::Literal<"replace", "add">;
  DefaultVal<
      Description<"replace: these are the whole animation. add: the other keyframes stay.", Mode>>
      mode;
};

/// What is changed: one of the three.
struct Item {
  Track* track = nullptr;
  Clip* clip = nullptr;
  TextItem* text = nullptr;
  ShapeItem* shape = nullptr;

  auto visit(const auto& call) const {
    return clip ? call(*clip) : text ? call(*text) : call(*shape);
  }
  ItemKind kind() const { return clip ? ItemKind::clip : text ? ItemKind::text : ItemKind::shape; }
  Ms start() const {
    return visit([](const auto& item) { return item.timeline_start_ms; });
  }
  Ms end() const {
    return visit([](const auto& item) { return end_ms(item); });
  }
  Ms stored_time(Ms at) const { return clip ? source_at(*clip, at) : at - start(); }
  Direction runs() const { return clip ? direction(*clip) : Direction::forwards; }
  AnimationsField& animations() const {
    return *visit([](auto& item) { return &item.animations; });
  }
  const std::vector<Keyframe>* keyframes(const std::string& property) const {
    return visit([&](const auto& item) { return keyframes_of(item, property); });
  }
  void clear_constant(const std::string& property) const {
    if (clip) editor::clear_constant(*clip, property);
    if (shape) editor::clear_constant(shape->style, property);
  }
};

Item find_item(ProjectDocument& document, const std::string& id) {
  for (Track& track : document.tracks) {
    if (auto* clips = clips_of(track)) {
      const auto clip = std::ranges::find(*clips, id, &Clip::id);
      if (clip != clips->end()) return {.track = &track, .clip = &*clip};
    } else {
      auto& items = *items_of(track);
      const auto text = std::ranges::find(items, id, &TextItem::id);
      if (text != items.end()) return {.track = &track, .text = &*text};
      const std::span<ShapeItem> shapes = shapes_of(track);
      const auto shape = std::ranges::find(shapes, id, &ShapeItem::id);
      if (shape != shapes.end()) return {.track = &track, .shape = &*shape};
    }
  }
  throw OperationError(kOp, "item_not_found", "no clip, text or shape with id " + id, "item_id");
}

/// On a clip that runs backwards a hold doesn't hold, so only one that is there can be sent back.
void check_easing(const std::vector<Keyframe>& present, const Keyframe& keyframe,
                  const std::string& field) {
  const std::string easing = keyframe.easing.value().name();
  if (easing != "hold") return;
  const auto same = std::ranges::find(present, keyframe.at_ms, &Keyframe::at_ms);
  if (same != present.end() && same->easing.value().name() == easing) return;
  throw OperationError(kOp, "easing_not_possible",
                       "hold doesn't work on a clip that runs backwards; use two keyframes one "
                       "frame apart",
                       field + ".easing");
}

/// Checks the given keyframes and gives them their stored times, still in order of time. `present`
/// are those the item has, in the same order.
std::vector<Keyframe> converted(const Item& item, const std::string& property,
                                const std::vector<NewKeyframe>& given,
                                const std::vector<Keyframe>& present) {
  std::vector<Keyframe> result;
  const Limits limits = limits_of(item.kind(), property);
  for (std::size_t i = 0; i < given.size(); ++i) {
    const std::string field = "keyframes." + std::to_string(i);
    const Ms at = given[i].at_ms.value();
    if (at < item.start() || at > item.end()) {
      throw OperationError(kOp, "keyframe_outside_item",
                           "at_ms must be within the item (" + std::to_string(item.start()) + "-" +
                               std::to_string(item.end()) + " ms)",
                           field + ".at_ms");
    }
    const Ms stored = item.stored_time(at);
    const bool backwards = item.runs() == Direction::backwards;
    if (!result.empty() &&
        (backwards ? stored >= result.back().at_ms : stored <= result.back().at_ms)) {
      throw OperationError(kOp, "keyframes_not_increasing",
                           "keyframes must be in order of time, each at a time of its own",
                           field + ".at_ms");
    }
    const int value = given[i].value.value();
    if (value < limits.least || value > limits.most) {
      throw OperationError(kOp, "value_out_of_range",
                           property + " must be from " + std::to_string(limits.least) + " to " +
                               std::to_string(limits.most),
                           field + ".value");
    }
    result.push_back({.at_ms = stored, .value = value, .easing = given[i].easing.value().value()});
    if (backwards) check_easing(present, result.back(), field);
  }
  return result;
}

CreatedIds set_item_keyframes(ProjectDocument& document, const SetKeyframesParams& p,
                              const EditContext&) {
  const Item item = find_item(document, p.item_id.value());
  check_unlocked(kOp, *item.track);
  const std::string property = p.property.value().name();
  if (!can_animate(*item.track, item.kind(), property)) {
    throw OperationError(
        kOp, "property_not_applicable",
        property + " can't be animated for an item on this " + track_kind(*item.track) + " track",
        "property");
  }
  if (item.runs() == Direction::mixed && !raw(p.keyframes).empty()) {
    throw OperationError(kOp, "keyframes_need_one_direction",
                         "clip " + item.clip->id +
                             " stands still, turns around or repeats, so a moment of it can come "
                             "more than once; it can't get keyframes",
                         "item_id");
  }
  const bool backwards = item.runs() == Direction::backwards;
  const std::vector<Keyframe>* before = item.keyframes(property);
  const std::vector<Keyframe> present =
      before ? (backwards ? in_other_order(*before) : *before) : std::vector<Keyframe>();
  std::vector<Keyframe> keyframes = converted(item, property, raw(p.keyframes), present);
  const bool add = p.mode.value().value().name() == "add";
  if (keyframes.empty() && (add || !before)) {
    throw OperationError(kOp, "nothing_to_change",
                         add ? "give at least one keyframe" : property + " isn't animated",
                         "keyframes");
  }
  if (add && before) {
    const auto earlier = [&](Ms a, Ms b) { return backwards ? a > b : a < b; };
    std::map<Ms, Keyframe, decltype(earlier)> all(earlier);
    for (const Keyframe& keyframe : present) all.insert_or_assign(keyframe.at_ms, keyframe);
    for (const Keyframe& keyframe : keyframes) all.insert_or_assign(keyframe.at_ms, keyframe);
    keyframes.clear();
    for (const auto& [at, keyframe] : all) keyframes.push_back(keyframe);
    if (keyframes.size() > kMost) {
      throw OperationError(kOp, "too_many_keyframes", "an animation can have at most 64 keyframes",
                           "keyframes");
    }
  }
  if (backwards) keyframes = in_other_order(keyframes);
  if (!keyframes.empty()) item.clear_constant(property);
  set_keyframes(item.animations(), property, std::move(keyframes));
  return {};
}

}  // namespace

OperationSpec set_keyframes_spec() {
  return edit_spec<SetKeyframesParams>(
      kOp,
      "Animate a value of one clip, text or shape: size, place, opacity or volume that changes "
      "while it "
      "plays, such as a slow zoom or a fade to black. Before the first keyframe and after the last "
      "one the value stays. Replaces the constant value of that property.",
      set_item_keyframes);
}

}  // namespace editor
