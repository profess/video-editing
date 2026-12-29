// Values that change over time. Times come in on the timeline and are stored as `Animation` says.
#include <algorithm>
#include <map>

#include "document/animation.hpp"
#include "document/properties.hpp"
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
  Description<"Timeline time (ms), inside the clip or text; its start and end are allowed.", Ms>
      at_ms;
  Description<"The value at this time, a whole number.", int> value;
  DefaultVal<Description<"How the value moves on to the next keyframe. hold jumps there.", Easing>>
      easing;
};

struct SetKeyframesParams {
  Description<"Id of the clip or text.", std::string> item_id;
  Description<
      "What changes over time. Clips on video tracks: all; clips on audio tracks: "
      "volume_percent; texts: opacity_percent and scale_percent.",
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

/// The clip or text to change.
struct Item {
  Track* track = nullptr;
  Clip* clip = nullptr;
  TextItem* text = nullptr;

  Ms start() const { return clip ? clip->timeline_start_ms : text->timeline_start_ms; }
  Ms end() const { return clip ? end_ms(*clip) : end_ms(*text); }
  Ms stored_time(Ms at) const { return clip ? source_at(*clip, at) : at - start(); }
  auto& animations() const { return clip ? clip->animations : text->animations; }
  const std::vector<Keyframe>* keyframes(const std::string& property) const {
    return clip ? keyframes_of(*clip, property) : keyframes_of(*text, property);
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
    }
  }
  throw OperationError(kOp, "item_not_found", "no clip or text with id " + id, "item_id");
}

/// Checks the given keyframes and gives them their stored times.
std::vector<Keyframe> converted(const Item& item, const std::string& property,
                                const std::vector<NewKeyframe>& given) {
  std::vector<Keyframe> result;
  const Limits limits = limits_of(property);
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
    if (!result.empty() && stored <= result.back().at_ms) {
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
  }
  return result;
}

/// The constant value goes when the animation comes.
void clear_constant(Clip& clip, const std::string& property) {
  if (property == "opacity_percent") clip.opacity_percent = OpacityPercent{};
  if (property == "scale_percent") clip.scale_percent = ScalePercent{};
  if (property == "x_percent") clip.x_percent = XPercent{};
  if (property == "y_percent") clip.y_percent = YPercent{};
  if (property == "volume_percent") clip.volume_percent = VolumePercent{};
}

CreatedIds set_item_keyframes(ProjectDocument& document, const SetKeyframesParams& p,
                              const EditContext&) {
  const Item item = find_item(document, p.item_id.value());
  check_unlocked(kOp, *item.track);
  const std::string property = p.property.value().name();
  if (!can_animate(*item.track, property)) {
    throw OperationError(
        kOp, "property_not_applicable",
        property + " can't be animated for an item on this " + track_kind(*item.track) + " track",
        "property");
  }
  std::vector<Keyframe> keyframes = converted(item, property, raw(p.keyframes));
  const std::vector<Keyframe>* before = item.keyframes(property);
  const bool add = p.mode.value().value().name() == "add";
  if (keyframes.empty() && (add || !before)) {
    throw OperationError(kOp, "nothing_to_change",
                         add ? "give at least one keyframe" : property + " isn't animated",
                         "keyframes");
  }
  if (add && before) {
    std::map<Ms, Keyframe> all;
    for (const Keyframe& keyframe : *before) all.insert_or_assign(keyframe.at_ms, keyframe);
    for (const Keyframe& keyframe : keyframes) all.insert_or_assign(keyframe.at_ms, keyframe);
    keyframes.clear();
    for (const auto& [at, keyframe] : all) keyframes.push_back(keyframe);
    if (keyframes.size() > kMost) {
      throw OperationError(kOp, "too_many_keyframes", "an animation can have at most 64 keyframes",
                           "keyframes");
    }
  }
  if (item.clip && !keyframes.empty()) clear_constant(*item.clip, property);
  set_keyframes(item.animations(), property, std::move(keyframes));
  return {};
}

}  // namespace

OperationSpec set_keyframes_spec() {
  return edit_spec<SetKeyframesParams>(
      kOp,
      "Animate a value of one clip or text: size, place, opacity or volume that changes while it "
      "plays, such as a slow zoom or a fade to black. Before the first keyframe and after the last "
      "one the value stays. Replaces the constant value of that property.",
      set_item_keyframes);
}

}  // namespace editor
