// Small corrections of a cut that keep the length of the whole edit (plan 22 §4.2).
#include <algorithm>
#include <cstdlib>
#include <limits>

#include "document/properties.hpp"
#include "document/time_map.hpp"
#include "document/transitions.hpp"
#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"

namespace editor {
namespace {

using rfl::Description;

constexpr const char* kOp = "roll_slip_slide";

struct RollSlipSlideParams {
  Description<"Id of the clip.", std::string> clip_id;
  Description<
      "roll: moves the cut at the start of the clip; the clip before gets longer and this one "
      "shorter. slip: the clip stays where it is and shows another part of its source. slide: the "
      "clip moves; its neighbours get longer and shorter to fit.",
      rfl::Literal<"roll", "slip", "slide">>
      mode;
  Description<
      "How far (ms), not 0. Positive: a later cut (roll), a later part of the source (slip), a "
      "later place (slide). Source time for slip, else timeline time.",
      Ms>
      by_ms;

  void check(const std::string& op) const {
    if (by_ms.value() != 0) return;
    throw OperationError(op, "params_invalid", "by_ms must not be 0", "by_ms");
  }
};

/// How far something can move, and why not further.
class Range {
 public:
  void limit_by_source(Ms least, Ms most) {
    source_least_ = std::max(source_least_, least);
    source_most_ = std::min(source_most_, most);
  }
  void limit_by_length(Ms least, Ms most) {
    length_least_ = std::max(length_least_, least);
    length_most_ = std::min(length_most_, most);
  }

  /// A clip with points can only get shorter.
  void limit_by_points(const Clip& clip, Ms least, Ms most) {
    if (least > points_least_) points_least_ = least, fixed_ = &clip;
    if (most < points_most_) points_most_ = most, fixed_ = &clip;
  }

  /// `start` is where a slid clip starts: it can't go before 0.
  void check(Ms by, Ms start = kFar) const {
    const std::string possible = "by_ms can be from " +
                                 std::to_string(std::max({source_least_, length_least_, -start})) +
                                 " to " + std::to_string(std::min(source_most_, length_most_));
    if (by < -start) {
      throw OperationError(kOp, "negative_time", "the clip would start before 0; " + possible,
                           "by_ms");
    }
    if (by < points_least_ || by > points_most_) refuse_time_map(kOp, *fixed_, "by_ms");
    if (by < source_least_ || by > source_most_) {
      throw OperationError(kOp, "source_range_invalid", "the file has nothing there; " + possible,
                           "by_ms");
    }
    if (by < length_least_ || by > length_most_) {
      throw OperationError(kOp, "too_short", "a clip would be shorter than one frame; " + possible,
                           "by_ms");
    }
  }

 private:
  static constexpr Ms kFar = std::numeric_limits<Ms>::max() / 4;
  Ms source_least_ = -kFar;
  Ms source_most_ = kFar;
  Ms length_least_ = -kFar;
  Ms length_most_ = kFar;
  Ms points_least_ = -kFar;
  Ms points_most_ = kFar;
  const Clip* fixed_ = nullptr;
};

/// The longest a clip can be on the timeline with `source_ms` of its file.
Ms longest(const Clip& clip, Ms source_ms) {
  return clip.retime.value() ? (100 * source_ms + 49) / speed_percent(clip) : source_ms;
}

void limit_start(const Clip& clip, const SourceLimits& file, Ms min_ms, Range& range) {
  const Ms length = duration_ms(clip);
  range.limit_by_length(std::numeric_limits<Ms>::min(), length - min_ms);
  if (has_time_map(clip)) {
    range.limit_by_points(clip, 0, std::numeric_limits<Ms>::max());
    return;
  }
  range.limit_by_source(length - longest(clip, clip.source_out_ms - file.least),
                        std::numeric_limits<Ms>::max());
}

void limit_end(const Clip& clip, const SourceLimits& file, Ms min_ms, Range& range) {
  const Ms length = duration_ms(clip);
  range.limit_by_length(min_ms - length, std::numeric_limits<Ms>::max());
  if (has_time_map(clip)) {
    range.limit_by_points(clip, std::numeric_limits<Ms>::min(), 0);
    return;
  }
  range.limit_by_source(std::numeric_limits<Ms>::min(),
                        longest(clip, file.most - clip.source_in_ms) - length);
}

/// Changes the length by exactly `by`. Returns how much of the source belongs to it, worked out
/// from the whole length: rounding only the change would add up over many steps.
Ms resize(Clip& clip, Ms by) {
  const Ms length = duration_ms(clip) + by;
  if (!clip.retime.value()) return length;
  const int speed = speed_percent(clip);
  clip.retime = std::optional(Retime{SpeedPercent(speed), length, {}});
  return divide(length * speed, 100);
}

void move_start(Clip& clip, Ms by) {
  if (has_time_map(clip)) {
    clip = piece(clip, clip.timeline_start_ms + by, end_ms(clip));
    return;
  }
  clip.source_in_ms = clip.source_out_ms - resize(clip, -by);
  clip.timeline_start_ms += by;
}

void move_end(Clip& clip, Ms by) {
  if (has_time_map(clip)) {
    clip = piece(clip, clip.timeline_start_ms, end_ms(clip) + by);
    return;
  }
  clip.source_out_ms = clip.source_in_ms + resize(clip, by);
}

SourceLimits limits_of(const Clip& clip, const EditContext& context) {
  if (const AssetInfo* asset = find_asset(context.assets, clip.asset_id)) {
    return source_limits(*asset);
  }
  throw OperationError(kOp, "asset_not_found", "asset " + clip.asset_id + " is missing");
}

void slip(Clip& clip, Ms by, const EditContext& context) {
  check_no_time_map(kOp, clip, "clip_id");
  Range range;
  const SourceLimits file = limits_of(clip, context);
  range.limit_by_source(file.least - clip.source_in_ms, file.most - clip.source_out_ms);
  range.check(by);
  clip.source_in_ms += by;
  clip.source_out_ms += by;
  shift_keyframes(clip, by);
}

CreatedIds roll_slip_slide(ProjectDocument& document, const RollSlipSlideParams& p,
                           const EditContext& context) {
  auto [track, clip] = find_clip(document, kOp, p.clip_id.value());
  check_unlocked(kOp, track);
  const std::string mode = p.mode.value().name();
  const Ms by = p.by_ms.value();
  if (mode == "slip") {
    slip(clip, by, context);
    return {};
  }

  std::vector<Clip>& clips = *clips_of(track);
  const auto i = static_cast<std::size_t>(&clip - clips.data());
  const Ms min_ms = min_duration_ms(document);
  Clip* before = clip_before(clips, i, min_ms) ? &clips[i - 1] : nullptr;
  Range range;
  if (before) limit_end(*before, limits_of(*before, context), min_ms, range);
  if (mode == "roll") {
    if (!before) {
      throw OperationError(kOp, "no_clip_before",
                           "no clip ends right before clip " + clip.id + " starts", "clip_id");
    }
    limit_start(clip, limits_of(clip, context), min_ms, range);
    range.check(by);
    move_end(*before, by);
    move_start(clip, by);
    return {};
  }

  Clip* after = clip_before(clips, i + 1, min_ms) ? &clips[i + 1] : nullptr;
  if (!before && !after) {
    throw OperationError(kOp, "no_neighbours",
                         "no clip touches clip " + clip.id +
                             ", so nothing fits itself to it; use "
                             "move_clip",
                         "clip_id");
  }
  if (after) limit_start(*after, limits_of(*after, context), min_ms, range);
  range.check(by, clip.timeline_start_ms);
  if (before) move_end(*before, by);
  if (after) move_start(*after, by);
  clip.timeline_start_ms += by;
  check_overlap(kOp, track, clip, "by_ms");
  return {};
}

}  // namespace

OperationSpec roll_slip_slide_spec() {
  return edit_spec<RollSlipSlideParams>(
      kOp,
      "Correct a cut without changing the length of the whole edit: move the cut between a clip "
      "and the one before it (roll), show another part of the source in the same place (slip), or "
      "move a clip between its neighbours (slide). To change the total length use trim_clip.",
      roll_slip_slide);
}

}  // namespace editor
