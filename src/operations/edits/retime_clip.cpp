// Speed that changes, and time that stands still, runs backwards or starts again (plan 27 §4.6).
#include <algorithm>
#include <cmath>

#include "document/properties.hpp"
#include "document/time_map.hpp"
#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"

namespace editor {
namespace {

using rfl::DefaultVal;
using rfl::Description;
using Lines = std::vector<TimeLine>;

constexpr const char* kOp = "retime_clip";
/// Of one change of speed between two moments.
constexpr Ms kSteps = 16;

struct SpeedPoint {
  Description<"Timeline time (ms), as the clip is now.", Ms> at_ms;
  SpeedPercent speed_percent = SpeedPercent(100);
};

struct RetimeClipParams {
  Description<"Id of a clip on a video track.", std::string> clip_id;
  Description<
      "ramp: the speed changes evenly between the given points. reverse: backwards. freeze: the "
      "picture at at_ms stands still for hold_ms, then the clip goes on. boomerang: forwards, then "
      "backwards. loop: the clip `times` times. fit: one speed, so that it lasts exactly "
      "duration_ms. normal: 100 % and forwards again.",
      rfl::Literal<"ramp", "reverse", "freeze", "boomerang", "loop", "fit", "normal">>
      mode;
  using Points = rfl::Validator<std::vector<SpeedPoint>,
                                rfl::Size<rfl::AllOf<rfl::Minimum<2>, rfl::Maximum<20>>>>;
  Description<"Only for ramp: the speed at these moments, in order of time.", std::optional<Points>>
      points;
  Description<"Only for freeze: timeline time (ms); the clip's start and end are allowed.",
              std::optional<Ms>>
      at_ms;
  Description<"Only for freeze: how long it stands still (ms).",
              std::optional<IntBetween<1, 600000>>>
      hold_ms;
  Description<"Only for loop.", std::optional<IntBetween<2, 20>>> times;
  Description<"Only for fit: the new length (ms).",
              std::optional<rfl::Validator<Ms, rfl::Minimum<1>>>>
      duration_ms;
  using Ripple = Description<
      "true moves everything after the clip by the change in length; false moves nothing else.",
      bool>;
  DefaultVal<Ripple> ripple = Ripple(true);

  void check(const std::string& op) const {
    const std::string chosen = mode.value().name();
    const auto belongs = [&](const char* name, const auto& field, const char* to) {
      if (field.value().has_value() == (chosen == to)) return;
      throw OperationError(op, "params_invalid",
                           std::string(name) +
                               (chosen == to ? " is missing" : " is only for mode ") +
                               (chosen == to ? "" : to),
                           name);
    };
    belongs("points", points, "ramp");
    belongs("at_ms", at_ms, "freeze");
    belongs("hold_ms", hold_ms, "freeze");
    belongs("times", times, "loop");
    belongs("duration_ms", duration_ms, "fit");
    if (!points.value()) return;
    const std::vector<SpeedPoint>& given = raw(*points.value());
    for (std::size_t i = 1; i < given.size(); ++i) {
      if (given[i].at_ms.value() > given[i - 1].at_ms.value()) continue;
      throw OperationError(op, "params_invalid", "points must be in order of time",
                           "points." + std::to_string(i) + ".at_ms");
    }
  }
};

/// Within the clip, counted from its start.
Ms inside(const Clip& clip, Ms at, const std::string& field) {
  if (at >= clip.timeline_start_ms && at <= end_ms(clip)) return at - clip.timeline_start_ms;
  throw OperationError(kOp, "outside_clip",
                       "at_ms must be within the clip (" + std::to_string(clip.timeline_start_ms) +
                           "-" + std::to_string(end_ms(clip)) + " ms)",
                       field);
}

/// Collects the points of a ramp. Times and source times are rounded once, at the end.
class Ramp {
 public:
  explicit Ramp(Ms source) : source_{static_cast<double>(source)}, last_source_(source) {}

  /// Goes on to source time `to`, while the speed changes evenly from `a` to `b` percent.
  void go(Ms to, int a, int b) {
    const double from = source_;
    const double length = 200 * (static_cast<double>(to) - from) / (a + b);
    if (length <= 0) return;
    const Ms steps = a == b ? 1 : std::clamp<Ms>(static_cast<Ms>(length), 1, kSteps);
    for (Ms i = 1; i <= steps; ++i) {
      const double t = length * static_cast<double>(i) / static_cast<double>(steps);
      add(at_ + t, from + (a * t + (b - a) * t * t / (2 * length)) / 100);
    }
    at_ += length;
    source_ = static_cast<double>(to);
  }

  /// The last point stays in any case. Empty if it is too short for a line.
  Lines lines(Ms end_source) {
    const Ms end = std::llround(at_);
    while (!lines_.empty() && (lines_.back().end_ms >= end || last_source_ >= end_source)) {
      last_source_ = lines_.back().source_ms;
      last_at_ = lines_.back().at_ms;
      lines_.pop_back();
    }
    if (end > last_at_) lines_.push_back({last_at_, end, last_source_, end_source});
    return lines_;
  }

 private:
  void add(double at, double source) {
    const Ms at_ms = std::llround(at);
    const Ms source_ms = std::llround(source);
    if (at_ms <= last_at_ || source_ms <= last_source_) return;
    lines_.push_back({last_at_, at_ms, last_source_, source_ms});
    last_at_ = at_ms;
    last_source_ = source_ms;
  }

  Lines lines_;
  double at_ = 0;
  double source_;
  Ms last_at_ = 0;
  Ms last_source_;
};

Lines ramp(const Clip& clip, const std::vector<SpeedPoint>& points) {
  if (direction(clip) != Direction::forwards) refuse_time_map(kOp, clip, "clip_id");
  Ramp result(clip.source_in_ms);
  const auto speed = [&](std::size_t i) { return points[i].speed_percent.value(); };
  for (std::size_t i = 0; i < points.size(); ++i) {
    inside(clip, points[i].at_ms.value(), "points." + std::to_string(i) + ".at_ms");
    result.go(source_at(clip, points[i].at_ms.value()), speed(i == 0 ? 0 : i - 1), speed(i));
  }
  result.go(clip.source_out_ms, speed(points.size() - 1), speed(points.size() - 1));
  return result.lines(clip.source_out_ms);
}

Lines freeze(const Clip& clip, Ms at, Ms hold) {
  auto [lines, after] = split_lines(lines_of(clip), inside(clip, at, "at_ms"));
  const Ms source = source_at(clip, at);
  append_lines(lines, {{.end_ms = hold, .source_ms = source, .source_end_ms = source}});
  append_lines(lines, after);
  return lines;
}

Lines loop(const Lines& round, int times) {
  Lines lines = round;
  const TimeLine back{.end_ms = 1,
                      .source_ms = round.back().source_end_ms,
                      .source_end_ms = round.front().source_ms,
                      .jump = true};
  for (int i = 1; i < times; ++i) {
    append_lines(lines, {back});
    append_lines(lines, round);
  }
  return lines;
}

Lines fit(const Clip& clip, Ms length) {
  const Ms source = clip.source_out_ms - clip.source_in_ms;
  if (source * 100 > length * kMostSpeed || source * 100 < length * kLeastSpeed) {
    throw OperationError(kOp, "speed_not_possible",
                         "the speed can be from " + std::to_string(kLeastSpeed) + " to " +
                             std::to_string(kMostSpeed) + " %, so the clip can last from " +
                             std::to_string((source * 100 + kMostSpeed - 1) / kMostSpeed) + " to " +
                             std::to_string(source * 100 / kLeastSpeed) + " ms",
                         "duration_ms");
  }
  return {{.end_ms = length, .source_ms = clip.source_in_ms, .source_end_ms = clip.source_out_ms}};
}

/// The clip as the mode makes it, in its old place.
Clip retimed(const Clip& clip, const RetimeClipParams& p) {
  const std::string mode = p.mode.value().name();
  Clip result = clip;
  if (mode == "normal" || mode == "fit") {
    if (is_freeze(clip)) refuse_time_map(kOp, clip, "clip_id");  // nothing to go back to
    if (mode == "fit") {
      set_lines(result, fit(clip, raw(*p.duration_ms.value())));
      return result;
    }
    if (!clip.retime.value()) {
      throw OperationError(kOp, "nothing_to_change", "the clip plays normally already", "mode");
    }
    set_speed(result, 100);
    return result;
  }
  const Lines now = lines_of(clip);
  Lines lines = now;
  if (mode == "ramp") {
    lines = ramp(clip, raw(*p.points.value()));
  } else if (mode == "reverse") {
    lines = turned_around(now);
  } else if (mode == "freeze") {
    lines = freeze(clip, *p.at_ms.value(), p.hold_ms.value()->value());
  } else if (mode == "boomerang") {
    append_lines(lines, turned_around(now));
  } else {
    lines = loop(now, p.times.value()->value());
  }
  if (!lines.empty()) set_lines(result, lines, mode == "reverse" ? speed_percent(clip) : 100);
  const std::optional<Retime>& retime = result.retime.value();
  if (lines.empty()) result.retime = std::optional(Retime{});  // refused as too short
  if (retime && retime->points.value() && retime->points.value()->size() > kMaxTimePoints) {
    throw OperationError(
        kOp, "too_many_points",
        "the speed would change at more than " + std::to_string(kMaxTimePoints) + " points",
        "mode");
  }
  return result;
}

CreatedIds retime_clip(ProjectDocument& document, const RetimeClipParams& p,
                       const EditContext& context) {
  auto [track, clip] = find_clip(document, kOp, p.clip_id.value());
  check_unlocked(kOp, track);
  const AssetInfo* asset = find_asset(context.assets, clip.asset_id);
  if (is_audio(track) || (asset && asset->is_still)) {
    throw OperationError(kOp, "property_not_applicable",
                         "clip " + clip.id +
                             (is_audio(track) ? " is on an audio track" : " is a picture") +
                             "; only videos on video tracks can change their speed",
                         "clip_id");
  }
  if (const auto& hold = p.hold_ms.value()) {
    check_min_duration(document, kOp, hold->value(), "hold_ms");
  }
  Clip changed = retimed(clip, p);
  check_min_duration(document, kOp, duration_ms(changed), "mode");
  const Ms old_end = end_ms(clip);
  const Ms change = duration_ms(changed) - duration_ms(clip);
  clip = std::move(changed);
  if (raw(p.ripple)) {
    ripple(document, kOp, {track_id(track)}, old_end, change, std::nullopt,
           "Use ripple=false, or turn off sync_lock on that track with update_track.");
  } else {
    check_overlap(kOp, track, clip, "mode");
  }
  return {};
}

}  // namespace

OperationSpec retime_clip_spec() {
  return edit_spec<RetimeClipParams>(
      kOp,
      "Change how time runs in one clip: a speed ramp, backwards, a freeze frame, a loop, or an "
      "exact length. For one constant speed use set_clip_properties. fit, normal and a constant "
      "speed make a clip run forwards again, so for backwards at half speed set the speed first, "
      "then reverse. To change only a part of a clip, split it first.",
      retime_clip);
}

}  // namespace editor
