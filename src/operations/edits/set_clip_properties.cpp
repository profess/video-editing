// How clips play and look. The params are the list of properties: the agent's schema, the limits
// and the descriptions all come from them (plan 10 §4.1).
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

constexpr const char* kOp = "set_clip_properties";

struct SetClipPropertiesParams {
  using Ids = rfl::Validator<std::vector<std::string>,
                             rfl::Size<rfl::AllOf<rfl::Minimum<1>, rfl::Maximum<500>>>>;
  Description<"Ids of the clips; all get the same values.", Ids> clip_ids =
      Ids(std::vector<std::string>(1));
  Description<
      "Speed in percent: 50 is half speed, 200 is double speed, 100 is normal. From 25 to 400 the "
      "sound keeps its pitch; outside it is silent. Video tracks only.",
      std::optional<SpeedPercent>>
      speed_percent;
  VolumePercent volume_percent;
  ClipMuted muted;
  FadeIn fade_in_ms;
  FadeOut fade_out_ms;
  PanPercent pan_percent;
  ClipChannels channels;
  OpacityPercent opacity_percent;
  ScalePercent scale_percent;
  XPercent x_percent;
  YPercent y_percent;
  RotationDegrees rotation_degrees;
  FitMode fit;
  BrightnessPercent brightness_percent;
  ContrastPercent contrast_percent;
  SaturationPercent saturation_percent;
  WarmthPercent warmth_percent;
  ShakePercent shake_percent;
  FlipX flip_x;
  FlipY flip_y;
  Disabled disabled;
  using Ripple = Description<
      "Only with speed_percent: true moves everything after the clip by the change in length; "
      "false moves nothing else.",
      bool>;
  DefaultVal<Ripple> ripple = Ripple(true);
};

/// The given properties that only a clip on a video track can have, but for the speed.
std::vector<std::string> picture_properties(const SetClipPropertiesParams& p) {
  std::vector<std::string> names;
  const auto add = [&](const char* name, const auto& field) {
    if (field.value()) names.emplace_back(name);
  };
  add("opacity_percent", p.opacity_percent);
  add("scale_percent", p.scale_percent);
  add("x_percent", p.x_percent);
  add("y_percent", p.y_percent);
  add("rotation_degrees", p.rotation_degrees);
  add("fit", p.fit);
  add("brightness_percent", p.brightness_percent);
  add("contrast_percent", p.contrast_percent);
  add("saturation_percent", p.saturation_percent);
  add("warmth_percent", p.warmth_percent);
  add("shake_percent", p.shake_percent);
  add("flip_x", p.flip_x);
  add("flip_y", p.flip_y);
  return names;
}

void check_kind(const Target& target, const SetClipPropertiesParams& p,
                const EditContext& context) {
  const AssetInfo* asset = find_asset(context.assets, target.clip->asset_id);
  if (const auto& speed = p.speed_percent.value();
      asset && asset->is_still && speed && speed->value() != 100) {
    throw OperationError(kOp, "property_not_applicable",
                         "a picture has no speed (clip " + target.clip->id + ")", "speed_percent");
  }
  if (!is_audio(*target.track)) return;
  if (const auto names = picture_properties(p); !names.empty()) {
    throw OperationError(kOp, "property_not_applicable",
                         names.front() + " is for clips on video tracks; clip " + target.clip->id +
                             " is on an audio track",
                         names.front());
  }
  if (const auto& speed = p.speed_percent.value(); speed && speed->value() != 100) {
    throw OperationError(
        kOp, "speed_unsupported_on_audio",
        "the speed of a clip on an audio track can't be changed (clip " + target.clip->id + ")",
        "speed_percent");
  }
}

/// Sets a given value; the default removes the field, so that equal clips have equal JSON.
template <class Field, class Default>
void apply(const Field& given, const Default& preset, Field& field) {
  if (!given.value()) return;
  if (raw(*given.value()) == preset) {
    field = Field{};
  } else {
    field = given;
  }
}
/// The same for a property that can be animated: a constant value ends the animation.
template <class Field>
void apply(const Field& given, int preset, Field& field, Clip& clip, const char* property) {
  if (!given.value()) return;
  apply(given, preset, field);
  set_keyframes(clip.animations, property, {});
}

/// Fades that are given must fit. If only one is, the other makes room for it.
void set_fades(Clip& clip, Ms length, const SetClipPropertiesParams& p) {
  const auto given = [](const auto& field) -> std::optional<Ms> {
    if (!field.value()) return std::nullopt;
    return raw(*field.value());
  };
  const std::optional<Ms> in = given(p.fade_in_ms);
  const std::optional<Ms> out = given(p.fade_out_ms);
  if (!in && !out) return;
  if (in.value_or(0) + out.value_or(0) > length) {
    throw OperationError(kOp, "fades_too_long",
                         "the fades take " + std::to_string(in.value_or(0) + out.value_or(0)) +
                             " ms, but clip " + clip.id + " is " + std::to_string(length) +
                             " ms long",
                         out ? "fade_out_ms" : "fade_in_ms");
  }
  using Limited = rfl::Validator<Ms, rfl::Minimum<0>>;
  const auto set = [](auto& field, Ms value) {
    field = value == 0 ? std::optional<Limited>() : std::optional(Limited(value));
  };
  const Ms old_in = given(clip.fade_in_ms).value_or(0);
  const Ms old_out = given(clip.fade_out_ms).value_or(0);
  set(clip.fade_in_ms, in ? *in : std::min(old_in, length - *out));
  set(clip.fade_out_ms, out ? *out : std::min(old_out, length - *in));
}

/// A clip whose length the new speed changes.
struct Resized {
  Target target;
  Ms old_end;
  Ms change;
};

/// Clips over each other can only push what comes later by the same amount from the same place.
void check_not_stacked(const std::vector<Resized>& resized) {
  for (std::size_t b = 1; b < resized.size(); ++b) {
    for (std::size_t a = 0; a < b; ++a) {
      const Resized& first = resized[a];
      const Resized& second = resized[b];
      const bool over = first.target.clip->timeline_start_ms < second.old_end &&
                        second.target.clip->timeline_start_ms < first.old_end;
      if (!over || (first.old_end == second.old_end && first.change == second.change)) continue;
      throw OperationError(kOp, "stacked_clips",
                           "clips " + first.target.clip->id + " and " + second.target.clip->id +
                               " play at the same time but end differently, so what comes after "
                               "can't follow both. Use ripple=false, or change only one of them.",
                           second.target.field);
    }
  }
}

void change_speed(ProjectDocument& document, const std::vector<Target>& targets, int speed,
                  bool rippling) {
  std::vector<Resized> resized;
  for (const Target& target : targets) {
    Clip changed = *target.clip;
    set_speed(changed, speed);
    check_min_duration(document, kOp, duration_ms(changed), "speed_percent");
    const Ms change = duration_ms(changed) - duration_ms(*target.clip);
    if (change != 0) {
      resized.push_back({target, end_ms(*target.clip), change});
    } else {
      *target.clip = changed;
    }
  }
  if (!rippling) {
    for (const Resized& entry : resized) set_speed(*entry.target.clip, speed);
    for (const Resized& entry : resized) {
      check_overlap(kOp, *entry.target.track, *entry.target.clip, "speed_percent");
    }
    return;
  }
  check_not_stacked(resized);
  std::map<Ms, std::vector<Resized>, std::greater<>> by_end;  // the latest first
  for (const Resized& entry : resized) by_end[entry.old_end].push_back(entry);
  for (const auto& [old_end, group] : by_end) {
    std::vector<std::string> edited;
    for (const Resized& entry : group) {
      set_speed(*entry.target.clip, speed);
      edited.push_back(track_id(*entry.target.track));
    }
    ripple(document, kOp, edited, old_end, group.front().change, std::nullopt,
           "Use ripple=false, or turn off sync_lock on that track with update_track.");
  }
}

CreatedIds set_clip_properties(ProjectDocument& document, const SetClipPropertiesParams& p,
                               const EditContext& context) {
  const auto& speed = p.speed_percent.value();
  if (!speed && !p.volume_percent.value() && !p.muted.value() && !p.fade_in_ms.value() &&
      !p.fade_out_ms.value() && !p.pan_percent.value() && !p.channels.value() &&
      !p.disabled.value() && picture_properties(p).empty()) {
    throw OperationError(kOp, "nothing_to_change", "give at least one property to change");
  }
  const std::vector<Target> targets = find_clips(document, kOp, raw(p.clip_ids));
  for (const Target& target : targets) check_kind(target, p, context);
  if (speed) change_speed(document, targets, speed->value(), raw(p.ripple));
  for (const Target& target : targets) {
    Clip& clip = *target.clip;
    apply(p.volume_percent, 100, clip.volume_percent, clip, "volume_percent");
    apply(p.muted, false, clip.muted);
    set_fades(clip, duration_ms(clip), p);
    apply(p.pan_percent, 0, clip.pan_percent);
    if (const auto& channels = p.channels.value()) {
      clip.channels = channels->name() == "stereo" ? ClipChannels{} : p.channels;
    }
    apply(p.opacity_percent, 100, clip.opacity_percent, clip, "opacity_percent");
    apply(p.scale_percent, 100, clip.scale_percent, clip, "scale_percent");
    apply(p.x_percent, 0, clip.x_percent, clip, "x_percent");
    apply(p.y_percent, 0, clip.y_percent, clip, "y_percent");
    apply(p.rotation_degrees, 0, clip.rotation_degrees);
    if (p.fit.value()) clip.fit = p.fit.value()->name() == "contain" ? FitMode{} : p.fit;
    apply(p.brightness_percent, 0, clip.brightness_percent);
    apply(p.contrast_percent, 0, clip.contrast_percent);
    apply(p.saturation_percent, 0, clip.saturation_percent);
    apply(p.warmth_percent, 0, clip.warmth_percent);
    apply(p.shake_percent, 0, clip.shake_percent);
    apply(p.flip_x, false, clip.flip_x);
    apply(p.flip_y, false, clip.flip_y);
    apply(p.disabled, false, clip.disabled);
  }
  return {};
}

}  // namespace

OperationSpec set_clip_properties_spec() {
  return edit_spec<SetClipPropertiesParams>(
      kOp,
      "Change how clips play and look: speed, volume, fades of the sound, left and right, size, "
      "place, rotation, "
      "opacity, colours, shake, flip; or switch them off. Give every clip that should get the same "
      "values in one call. Changing the speed moves everything after the clip; for a clip on a "
      "track above the main video use ripple=false, so that the video below stays. To change only "
      "a part of a clip, split it first.",
      set_clip_properties);
}

}  // namespace editor
