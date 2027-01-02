// A part of the picture: what is shown of a clip, or where one of its effects works (plan 28
// §4.1).
#include <algorithm>
#include <cmath>
#include <utility>

#include "document/effects.hpp"
#include "document/masks.hpp"
#include "document/properties.hpp"
#include "document/time_map.hpp"
#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/effect_choice.hpp"
#include "operations/support/make_spec.hpp"
#include "operations/support/person_mask.hpp"
#include "operations/support/steady.hpp"

namespace editor {
namespace {

using rfl::DefaultVal;
using rfl::Description;

constexpr const char* kOp = "set_mask";

using Place = DecimalBetween<-100, 200>;
using Size = DecimalBetween<0, 300>;

struct NewPlace {
  Description<"Timeline time (ms), inside the clip.", Ms> at_ms;
  Place x_percent;
  Place y_percent;
  Description<"0: the area isn't there until the next place.", Size> width_percent;
  Size height_percent;
};

struct NewArea {
  Description<"person: everybody in the picture, without any other field. Only for videos.",
              MaskShape>
      shape;
  Description<"Its middle, from the left edge of the picture; default 50.", std::optional<Place>>
      x_percent;
  Description<"Its middle, from the top; default 50.", std::optional<Place>> y_percent;
  Description<"Of the picture's width.", std::optional<Size>> width_percent;
  Description<"Of the picture's height.", std::optional<Size>> height_percent;
  Description<
      "For an area that moves, instead of the four fields above: where it is at some "
      "times, in a straight line between them.",
      std::optional<rfl::Validator<
          std::vector<NewPlace>, rfl::Size<rfl::AllOf<rfl::Minimum<1>, rfl::Maximum<kMaxPlaces>>>>>>
      places;
  MaskCorner corner_percent;
  MaskRotation rotation_degrees;
};

struct NewMask {
  Description<
      "Together they are one area. Left out: those of the present mask stay.",
      std::optional<rfl::Validator<
          std::vector<NewArea>, rfl::Size<rfl::AllOf<rfl::Minimum<1>, rfl::Maximum<kMaxAreas>>>>>>
      areas;
  MaskFeather feather_percent;
  MaskInverted inverted;
  /// Only from planned edits. Then all times are source times.
  Description<"Set by the app.", std::optional<SearchedRange>> searched;
};

struct SetMaskParams {
  using Ids = rfl::Validator<std::vector<std::string>,
                             rfl::Size<rfl::AllOf<rfl::Minimum<1>, rfl::Maximum<500>>>>;
  Description<"Ids of the clips; all get the same mask. Video tracks only.", Ids> clip_ids =
      Ids(std::vector<std::string>(1));
  Description<"Limit this effect of the clips to the area. Left out: the clips are cut out.",
              std::optional<EffectType>>
      effect;
  Description<
      "Which one, if a clip has two effects of this type: its place in the list of "
      "effects, from 0. Only for one clip.",
      std::optional<IntBetween<0, 7>>>
      effect_index;
  Description<"The area. Either this or remove.", std::optional<NewMask>> mask;
  Description<"true takes the mask away.", std::optional<bool>> remove;

  void check(const std::string& op) const {
    const bool takes_away = remove.value().value_or(false);
    if (takes_away == mask.value().has_value()) {
      throw OperationError(op, "params_invalid", "give either mask or remove: true", "mask");
    }
    if (!effect_index.value()) return;
    if (!effect.value()) {
      throw OperationError(op, "params_invalid", "effect_index needs effect", "effect_index");
    }
    if (raw(clip_ids).size() != 1) {
      throw OperationError(op, "params_invalid", "effect_index is for one clip only",
                           "effect_index");
    }
  }
};

[[noreturn]] void fail(const char* rule, const std::string& message, const std::string& field) {
  throw OperationError(kOp, rule, message, field);
}

/// Percent to thousandths.
int thousandths(double percent) { return static_cast<int>(std::lround(percent * 10)); }

/// The places of a moving area, at times of the source.
std::vector<AreaPlace> converted(const std::vector<NewPlace>& given, const Clip& clip,
                                 bool in_source_time, const std::string& field) {
  std::vector<AreaPlace> places;
  const Direction runs = in_source_time ? Direction::forwards : direction(clip);
  if (runs == Direction::mixed) {
    fail("keyframes_need_one_direction",
         "clip " + clip.id +
             " stands still, turns around or repeats, so a moment of it can come "
             "more than once; its mask can't move",
         field);
  }
  const bool backwards = runs == Direction::backwards;
  for (std::size_t i = 0; i < given.size(); ++i) {
    const std::string at_field = field + "." + std::to_string(i) + ".at_ms";
    Ms at = given[i].at_ms.value();
    if (!in_source_time) {
      if (at < clip.timeline_start_ms || at > end_ms(clip)) {
        fail("outside_clip",
             "at_ms must be within the clip (" + std::to_string(clip.timeline_start_ms) + "-" +
                 std::to_string(end_ms(clip)) + " ms)",
             at_field);
      }
      at = source_at(clip, at);
    }
    if (!places.empty() && (backwards ? at >= places.back().at_ms : at <= places.back().at_ms)) {
      fail("places_not_increasing", "places must be in order of time, each at a time of its own",
           at_field);
    }
    places.push_back({.at_ms = at,
                      .x = thousandths(given[i].x_percent.value()),
                      .y = thousandths(given[i].y_percent.value()),
                      .width = thousandths(raw(given[i].width_percent)),
                      .height = thousandths(given[i].height_percent.value())});
  }
  if (backwards) std::ranges::reverse(places);  // stored in the order of the source
  return places;
}

std::vector<MaskArea> areas_from(const std::vector<NewArea>& given, const Clip& clip,
                                 bool in_source_time, bool several_clips) {
  std::vector<MaskArea> areas;
  for (std::size_t i = 0; i < given.size(); ++i) {
    const NewArea& area = given[i];
    const std::string field = "mask.areas." + std::to_string(i);
    const auto percent = [](const auto& value) -> std::optional<double> {
      if (!value.value()) return std::nullopt;
      return value.value()->value();
    };
    const auto x = percent(area.x_percent);
    const auto y = percent(area.y_percent);
    const auto width = percent(area.width_percent);
    const auto height = percent(area.height_percent);
    const auto& moving = area.places.value();
    if (area.shape.value().name() == "person") {
      if (given.size() > 1 || moving || x || y || width || height || area.corner_percent.value() ||
          area.rotation_degrees.value()) {
        fail("params_invalid",
             "a person has no place, size, corners or rotation, and no other area beside it",
             field);
      }
      areas.push_back({.shape = area.shape.value(), .places = {}});
      continue;
    }
    if (moving ? x || y || width || height : !width || !height) {
      fail("params_invalid", "an area needs width_percent and height_percent, or places; not both",
           field);
    }
    if (moving && several_clips) {
      fail("params_invalid", "places are for one clip only", field + ".places");
    }
    areas.push_back(
        {.shape = area.shape.value(),
         .places = moving ? converted(moving->value(), clip, in_source_time, field + ".places")
                          : std::vector<AreaPlace>{{.at_ms = 0,
                                                    .x = thousandths(x.value_or(50)),
                                                    .y = thousandths(y.value_or(50)),
                                                    .width = thousandths(*width),
                                                    .height = thousandths(*height)}},
         .corner_percent = area.corner_percent,
         .rotation_degrees = area.rotation_degrees});
  }
  return areas;
}

/// The mask that the clip or effect gets instead of the one it has.
Mask changed(const std::optional<Mask>& before, const NewMask& given, const Clip& clip,
             bool of_effect, bool several_clips) {
  const auto& areas = given.areas.value();
  const auto& searched = given.searched.value();
  if (searched && !of_effect) {
    fail("params_invalid", "searched is for masks of effects", "mask.searched");
  }
  if (searched && searched->start_ms > searched->end_ms) {
    fail("places_not_increasing", "searched must not end before its start", "mask.searched");
  }
  if (!areas) {
    if (!before) fail("params_invalid", "clip " + clip.id + " has no mask yet; give areas", "mask");
    if (searched) fail("params_invalid", "searched needs areas", "mask.searched");
    if (!given.feather_percent.value() && !given.inverted.value()) {
      fail("params_invalid", "give areas, feather_percent or inverted", "mask");
    }
  }
  if (before && is_searched(*before) && !searched && (areas || given.inverted.value())) {
    fail("mask_is_searched",
         "this mask follows faces; only its feather_percent can be changed, or remove it",
         areas ? "mask.areas" : "mask.inverted");
  }
  Mask mask =
      areas ? Mask{.areas = areas_from(areas->value(), clip, searched.has_value(), several_clips)}
            : *before;
  if (areas || given.feather_percent.value()) mask.feather_percent = given.feather_percent;
  if (areas || given.inverted.value()) mask.inverted = given.inverted;
  if (has_person(mask) && (given.feather_percent.value() || searched)) {
    fail("params_invalid", "the outline of a person can only be inverted; leave out the rest",
         searched ? "mask.searched" : "mask.feather_percent");
  }
  if (searched) mask.searched = searched;
  return normal(std::move(mask));
}

CreatedIds set_mask(ProjectDocument& document, const SetMaskParams& p, const EditContext& context) {
  const std::vector<Target> targets = find_clips(document, kOp, raw(p.clip_ids));
  for (const Target& target : targets) {
    if (!is_audio(*target.track)) continue;
    fail("property_not_applicable",
         "masks are for clips on video tracks; clip " + target.clip->id + " is on an audio track",
         target.field);
  }
  const auto& type = p.effect.value();
  const std::optional<int> index =
      p.effect_index.value() ? std::optional(p.effect_index.value()->value()) : std::nullopt;
  bool any_change = false;
  for (const Target& target : targets) {
    Clip& clip = *target.clip;
    std::vector<Effect> effects = effects_of(clip);
    Effect* effect = type ? &effects[find_effect(kOp, clip, type->name(), index)] : nullptr;
    const std::optional<Mask> before = effect ? effect->mask.value() : clip.mask.value();
    std::optional<Mask> after;
    if (const auto& given = p.mask.value()) {
      after = changed(before, *given, clip, effect != nullptr, targets.size() > 1);
    }
    any_change = any_change || !same_masks(before, after);
    if (effect) {
      effect->mask = std::move(after);
      clip.effects = std::optional(std::move(effects));
    } else {
      clip.mask = std::move(after);
    }
    if (p.mask.value()) check_person(kOp, "mask", clip, context);
  }
  if (!any_change) {
    fail("nothing_to_change",
         p.mask.value() ? "the mask is exactly like this already" : "there is no mask to remove",
         "mask");
  }
  check_steady(kOp, "mask", targets);
  return {};
}

}  // namespace

OperationSpec set_mask_spec() {
  return edit_spec<SetMaskParams>(
      kOp,
      "Show only a part of clips' pictures (crop, round corners, a circle), or limit one effect "
      "that the clips have already to a part of the picture, such as a blur on one place. Places "
      "and sizes are in percent of the clip's own picture, before it is moved or scaled: 50, 50 "
      "is its middle. A circle is an ellipse whose width_percent is its height_percent times the "
      "picture's height divided by its width. inverted means everything but the area. The single "
      "area {\"shape\": \"person\"} is the persons in a video: it takes the background away, or "
      "limits an effect to them.",
      set_mask);
}

}  // namespace editor
