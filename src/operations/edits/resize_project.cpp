// Another width and height for the whole project (plan 26 §4.6).
#include <algorithm>
#include <string>

#include "document/animation.hpp"
#include "document/canvas.hpp"
#include "document/properties.hpp"
#include "document/text_style.hpp"
#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"

namespace editor {
namespace {

using rfl::DefaultVal;
using rfl::Description;

constexpr const char* kOp = "resize_project";
constexpr int kLargestScale = 1000;
constexpr int kTextWidth = 90;

struct ResizeProjectParams {
  using Side = IntBetween<16, 3840>;
  using Clips = Description<
      "fill: pictures that were shown whole are enlarged until they cover the new picture, so "
      "their edges are cut off. keep: no clip changes, so there may be black bars.",
      rfl::Literal<"fill", "keep">>;

  Side width = 1920;
  Side height = 1080;
  DefaultVal<Clips> clips = Clips(rfl::Literal<"fill", "keep">::make<"fill">());
};

struct Canvas {
  int width = 0;
  int height = 0;
  int shorter() const { return std::min(width, height); }
};

/// The smallest scale at which a picture covers the canvas, in percent of its contain size.
int fill_scale(const Rect& rect, const Canvas& canvas) {
  const auto needed = [](int canvas_side, int side) {
    return (100 * canvas_side + side - 1) / side;
  };
  return std::max(needed(canvas.width, rect.width), needed(canvas.height, rect.height));
}

/// But for a pixel, which rounding can take. Position, rotation and opacity don't count.
bool covered(const Rect& rect, int scale, const Canvas& canvas) {
  return rect.width * scale + 100 >= canvas.width * 100 &&
         rect.height * scale + 100 >= canvas.height * 100;
}

/// Makes a clip cover the new canvas, if its picture was shown as usual on the old one.
void fill(Clip& clip, const AssetInfo& asset, bool on_main_track, const Canvas& old,
          const Canvas& now) {
  if (fit_of(clip) != "contain" || keyframes_of(clip, "scale_percent")) return;
  const Rect before = contain_rect(asset.width, asset.height, old.width, old.height);
  const int scale = scale_percent(clip);
  // What an earlier change of the size gave isn't the user's own.
  if (scale != 100 && scale != fill_scale(before, old)) return;
  if (!on_main_track && !covered(before, scale, old)) return;
  const int wanted =
      fill_scale(contain_rect(asset.width, asset.height, now.width, now.height), now);
  if (wanted == 100 || wanted > kLargestScale) {
    clip.scale_percent = ScalePercent{};
  } else {
    clip.scale_percent = ScalePercent(IntBetween<10, 1000>(wanted));
  }
  if (wanted > kLargestScale) clip.fit = FitMode(ClipFit::make<"cover">());
}

void fit_text(TextStyle& style, const Canvas& old, const Canvas& now) {
  const auto size =
      static_cast<int>(divide(std::int64_t{raw(style.font_size)} * now.shorter(), old.shorter()));
  style.font_size = FontSize(IntBetween<8, 400>(std::clamp(size, 8, 400)));
  // Nobody here can measure a text, so each is given a width if there is less room for it.
  const bool narrower =
      std::int64_t{now.width} * old.shorter() < std::int64_t{old.width} * now.shorter();
  if (narrower && !width_percent(style)) {
    style.width_percent = TextWidth(IntBetween<10, 100>(kTextWidth));
  }
}

void check_size(const Canvas& old, const Canvas& now, int fps) {
  for (const auto& [side, field] : {std::pair{now.width, "width"}, {now.height, "height"}}) {
    if (side % 2 != 0) {
      throw OperationError(
          kOp, "size_not_even",
          std::string(field) + " must be even, such as " + std::to_string(side + 1), field);
    }
  }
  if (is_too_heavy(now.width, now.height, fps)) {
    const CanvasSize most = largest_canvas(now.width, now.height, fps);
    throw OperationError(kOp, "size_too_heavy",
                         "at " + std::to_string(fps) +
                             " fps a video of this shape can be at most " +
                             std::to_string(most.width) + " x " + std::to_string(most.height),
                         "width");
  }
  if (now.width == old.width && now.height == old.height) {
    throw OperationError(kOp, "nothing_to_change", "the project has this size already", "width");
  }
}

CreatedIds resize_project(ProjectDocument& document, const ResizeProjectParams& p,
                          const EditContext& context) {
  const Canvas old{raw(document.settings.width), raw(document.settings.height)};
  const Canvas now{p.width.value(), p.height.value()};
  check_size(old, now, raw(document.settings.fps));
  document.settings.width = IntBetween<16, 3840>(now.width);
  document.settings.height = IntBetween<16, 3840>(now.height);
  const std::string main = track_id(main_track(document));
  const bool fills = p.clips.value().value().name() == "fill";
  for (Track& track : document.tracks) {
    Track changed = track;
    if (std::vector<Clip>* clips = clips_of(changed); clips && is_video(changed) && fills) {
      for (Clip& clip : *clips) {
        fill(clip, *find_asset(context.assets, clip.asset_id), track_id(track) == main, old, now);
      }
    } else if (std::vector<TextItem>* items = items_of(changed)) {
      for (TextItem& item : *items) fit_text(item.style.value(), old, now);
    }
    if (is_locked(track) && rfl::json::write(changed) != rfl::json::write(track)) {
      throw OperationError(kOp, "track_locked",
                           "track '" + track_id(track) + "' (" + track_name(track) +
                               ") is locked and would change; unlock it with update_track first");
    }
    track = std::move(changed);
  }
  return {};
}

}  // namespace

OperationSpec resize_project_spec() {
  return edit_spec<ResizeProjectParams>(
      kOp,
      "Change the size of the video in pixels, such as 1080 x 1920 for a vertical one. Both sides "
      "must be even. Times don't change, and the sizes of texts follow.",
      resize_project);
}

}  // namespace editor
