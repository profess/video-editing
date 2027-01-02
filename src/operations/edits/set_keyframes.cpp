// Values that change over time. Times come in on the timeline and are stored as `Animation` says.
#include <algorithm>
#include <map>

#include "document/animation.hpp"
#include "document/effects.hpp"
#include "document/properties.hpp"
#include "document/shapes.hpp"
#include "document/time_map.hpp"
#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/effect_choice.hpp"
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
  DefaultVal<Description<
      "How the value moves on to the next keyframe. hold: it stays and jumps there, to switch "
      "something on and off. The others move all the way.",
      Easing>>
      easing;
};

/// The names of `AnimatedProperty`, and the amount of an effect.
using Property =
    rfl::Literal<"opacity_percent", "scale_percent", "x_percent", "y_percent", "volume_percent",
                 "rotation_degrees", "brightness_percent", "contrast_percent", "saturation_percent",
                 "warmth_percent", "effect_amount">;
constexpr const char* kEffectAmount = "effect_amount";

struct SetKeyframesParams {
  Description<"Id of the clip, text or shape.", std::string> item_id;
  Description<
      "What changes over time. Clips on video tracks: all; clips on audio tracks: "
      "volume_percent; texts: opacity_percent and scale_percent; shapes: these, x_percent and "
      "y_percent. effect_amount: the amount_percent of an effect that the clip has already.",
      Property>
      property;
  Description<"Only with effect_amount, and needed then: the type of the effect.",
              std::optional<EffectType>>
      effect;
  Description<
      "Which one, if the clip has two effects of this type: its place in the list of effects, "
      "from 0.",
      std::optional<IntBetween<0, 7>>>
      effect_index;
  using List = rfl::Validator<std::vector<NewKeyframe>, rfl::Size<rfl::Maximum<kMost>>>;
  Description<"In order of time. An empty list with mode replace removes the animation.", List>
      keyframes;
  using Mode = rfl::Literal<"replace", "add">;
  DefaultVal<
      Description<"replace: these are the whole animation. add: the other keyframes stay.", Mode>>
      mode;

  void check(const std::string& op) const {
    if (property.value().name() == kEffectAmount) {
      if (effect.value()) return;
      throw OperationError(op, "params_invalid", "effect_amount needs effect", "effect");
    }
    if (effect.value() || effect_index.value()) {
      throw OperationError(op, "params_invalid", "only for the property effect_amount",
                           effect.value() ? "effect" : "effect_index");
    }
  }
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
  /// These are the whole animation from now on.
  void set(const std::string& property, std::vector<Keyframe> keyframes) const {
    if (!keyframes.empty()) {  // they replace the constant value
      if (clip) clip_property(property).clear_constant(*clip);
      if (shape) clear_constant(shape->style, property);
    }
    set_keyframes(animations(), property, std::move(keyframes));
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

/// On a clip that runs backwards these would play backwards, so only one that is there can be sent
/// back.
void check_easing(const std::vector<Keyframe>& present, const Keyframe& keyframe,
                  const std::string& field) {
  const Easing easing = keyframe.easing.value();
  if (has_mirror_image(easing)) return;
  const auto same = std::ranges::find(present, keyframe.at_ms, &Keyframe::at_ms);
  if (same != present.end() && same->easing.value() == easing) return;
  throw OperationError(kOp, "easing_not_possible",
                       easing.name() + " doesn't work on a clip that runs backwards" +
                           (easing.name() == "hold" ? "; use two keyframes one frame apart" : ""),
                       field + ".easing");
}

/// Checks the given keyframes and gives them their stored times, still in order of time. `present`
/// are those the item has, in the same order.
std::vector<Keyframe> converted(const Item& item, const std::string& property, Limits limits,
                                const std::vector<NewKeyframe>& given,
                                const std::vector<Keyframe>& present) {
  std::vector<Keyframe> result;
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

/// The whole animation after the edit, in order of the stored times.
std::vector<Keyframe> changed(const Item& item, const std::string& property, Limits limits,
                              const std::vector<Keyframe>& before, const SetKeyframesParams& p) {
  const bool backwards = item.runs() == Direction::backwards;
  const std::vector<Keyframe> present = backwards ? in_other_order(before) : before;
  std::vector<Keyframe> keyframes = converted(item, property, limits, raw(p.keyframes), present);
  const bool add = p.mode.value().value().name() == "add";
  if (keyframes.empty() && (add || before.empty())) {
    throw OperationError(kOp, "nothing_to_change",
                         add ? "give at least one keyframe" : property + " isn't animated",
                         "keyframes");
  }
  if (add) {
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
  return backwards ? in_other_order(keyframes) : keyframes;
}

void set_effect_amount(const Item& item, const SetKeyframesParams& p) {
  Clip& clip = *item.clip;
  const std::optional<int> index =
      p.effect_index.value() ? std::optional(p.effect_index.value()->value()) : std::nullopt;
  const std::size_t place = find_effect(kOp, clip, p.effect.value()->name(), index);
  std::vector<Effect> effects = effects_of(clip);
  Effect& effect = effects[place];
  const EffectKind& kind = kind_of(effect);
  if (!kind.amount) {
    throw OperationError(kOp, "setting_not_available", kind.type + " has no amount_percent",
                         "effect");
  }
  set_amount_keyframes(
      effect, changed(item, kEffectAmount, amount_limits(kind), amount_keyframes(effect), p));
  clip.effects = std::optional(std::move(effects));
}

CreatedIds set_item_keyframes(ProjectDocument& document, const SetKeyframesParams& p,
                              const EditContext&) {
  const Item item = find_item(document, p.item_id.value());
  check_unlocked(kOp, *item.track);
  const std::string property = p.property.value().name();
  const bool of_effect = property == kEffectAmount;
  if (of_effect ? !item.clip || is_audio(*item.track)
                : !can_animate(*item.track, item.kind(), property)) {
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
  if (of_effect) {
    set_effect_amount(item, p);
    return {};
  }
  const std::vector<Keyframe>* before = item.keyframes(property);
  item.set(property, changed(item, property, limits_of(item.kind(), property),
                             before ? *before : std::vector<Keyframe>(), p));
  return {};
}

}  // namespace

OperationSpec set_keyframes_spec() {
  return edit_spec<SetKeyframesParams>(
      kOp,
      "Animate a value of one clip, text or shape: size, place, rotation, opacity, colours, volume "
      "or the strength of an effect that changes while it plays, such as a slow zoom, a fade to "
      "black or a blur for a moment. Before the first keyframe and after the last "
      "one the value stays. Replaces the constant value of that property.",
      set_item_keyframes);
}

}  // namespace editor
