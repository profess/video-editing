#include "app/editor/timeline_controller.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace editor {
namespace {

constexpr double kMinZoom = 5;
constexpr double kMaxZoom = 400;
/// Room after the last clip.
constexpr Ms kTail = 10'000;
/// Smaller movements are clicks.
constexpr double kClickPx = 3;
/// This close to a clip's edge the pointer trims.
constexpr double kEdgePx = 6;

}  // namespace

void TimelineController::set_session(EditorSession* session) {
  if (session_ == session) return;
  if (session_) session_->disconnect(this);
  session_ = session;
  if (session_) {
    connect(session_, &EditorSession::documentChanged, this,
            &TimelineController::contentWidthChanged);
  }
  emit sessionChanged();
  emit contentWidthChanged();
}

double TimelineController::content_width() const {
  return to_px((session_ ? session_->duration() : 0) + kTail, px_per_second_);
}

void TimelineController::zoom(double factor) {
  const double next = std::clamp(px_per_second_ * factor, kMinZoom, kMaxZoom);
  if (next == px_per_second_) return;
  px_per_second_ = next;
  emit zoomChanged();
  emit contentWidthChanged();
}

SnapContext TimelineController::snap(bool to_playhead, const std::string& excluded) const {
  SnapContext context{.fps = session_->fps(), .px_per_second = px_per_second_};
  if (snapping_) {
    context.targets = snap_targets(
        session_->document(),
        to_playhead ? std::optional<Ms>(session_->playhead_ms()) : std::nullopt, excluded);
  }
  return context;
}

std::optional<TimelineController::Hit> TimelineController::hit(double x, double y) const {
  if (!session_) return std::nullopt;
  const Destination place = destination(y);
  const auto* on = std::get_if<OnTrack>(&place);
  if (!on) return std::nullopt;
  const Track* track = find_track(session_->document(), on->id);
  std::optional<Hit> found;
  double nearest = 0;
  const auto look = [&](const std::string& id, Ms start, Ms end, bool is_text) {
    const double left = to_px(start, px_per_second_);
    const double right = std::max(to_px(end, px_per_second_), left + 2);
    if (x < left || x > right) return;
    // Short clips keep a middle to grab.
    const double edge = std::min(kEdgePx, (right - left) / 4);
    const double inside = std::min(x - left, right - x);
    if (found && inside <= nearest)
      return;  // where two clips touch, the one more under the pointer
    nearest = inside;
    DragKind kind = DragKind::move;
    if (x - left < edge) kind = DragKind::trim_start;
    if (right - x < edge) kind = DragKind::trim_end;
    found = Hit{.id = id, .is_text = is_text, .kind = kind};
  };
  if (const std::vector<Clip>* clips = clips_of(*track)) {
    for (const Clip& clip : *clips) look(clip.id, clip.timeline_start_ms, end_ms(clip), false);
  } else {
    for (const TextItem& item : *items_of(*track)) {
      look(item.id, item.timeline_start_ms, end_ms(item), true);
    }
  }
  return found;
}

Destination TimelineController::destination(double y) const {
  if (y < 0) return {};
  if (y < kZoneHeight) return OnNewTrack{"video"};
  const std::vector<const Track*> rows = displayed_tracks(session_->document());
  const auto row = static_cast<std::size_t>((y - kZoneHeight) / kRowHeight);
  if (row < rows.size()) return OnTrack{track_id(*rows[row])};
  const double end = kZoneHeight + static_cast<double>(rows.size()) * kRowHeight;
  if (y < end + kZoneHeight) return OnNewTrack{"audio"};
  return {};
}

QString TimelineController::actionAt(double x, double y) const {
  const std::optional<Hit> under = hit(x, y);
  if (!under) return {};
  return under->kind == DragKind::move ? QStringLiteral("move") : QStringLiteral("trim");
}

QString TimelineController::dragged_id() const {
  return dragging_ && pressed_ ? QString::fromStdString(pressed_->id) : QString();
}

// --- pressing and dragging ---

void TimelineController::press(double x, double y) {
  if (!session_) return;
  end_drag();
  pressed_ = hit(x, y);
  pressed_x_ = x;
  pressed_y_ = y;
  if (pressed_) return;
  session_->select({});
  scrub(x);
}

void TimelineController::move(double x, double y, bool shift) {
  if (!session_ || !pressed_ || session_->proposed()) return;
  if (!dragging_ && std::hypot(x - pressed_x_, y - pressed_y_) < kClickPx) return;
  if (!dragging_) {
    dragging_ = true;
    session_->select(QString::fromStdString(pressed_->id));
  }
  const Ms delta = to_ms(x, px_per_second_) - to_ms(pressed_x_, px_per_second_);
  const Destination place = destination(y);
  const SnapContext context = snap(true, pressed_->id);
  const ProjectDocument& document = session_->document();
  show(pressed_->is_text ? text_drag(document, session_->context(), pressed_->id, pressed_->kind,
                                     delta, place, context)
                         : clip_drag(document, session_->context(), pressed_->id, pressed_->kind,
                                     delta, shift, place, context),
       pressed_->kind == DragKind::move ? place : Destination{});
}

/// Shows what a drag would do, and remembers its operations for the release.
void TimelineController::show(DragResult result, const Destination& destination) {
  ghost_.clear();
  if (const auto* added = std::get_if<OnNewTrack>(&destination); added && result.preview) {
    // The new track has no row yet, so its clip is shown in the zone.
    for (const Track& track : result.preview->tracks) {
      if (!track_id(track).starts_with(kPreviewId)) continue;
      const std::vector<Clip>* clips = clips_of(track);
      if (!clips || clips->empty()) continue;
      const Clip& clip = clips->front();
      const MediaEntry* entry = session_->project().find_media(clip.asset_id);
      ghost_ = {{"kind", QString::fromStdString(added->kind)},
                {"startMs", clip.timeline_start_ms},
                {"durationMs", duration_ms(clip)},
                {"label", entry ? QString::fromStdString(entry->info.original_filename) : ""}};
    }
  }
  rejection_ = result.rejection ? QString::fromStdString(*result.rejection) : QString();
  operations_ = std::move(result.operations);
  session_->show_drag(std::move(result.preview));
  emit dragChanged();
}

void TimelineController::release() {
  if (!session_ || !pressed_) return;
  const Hit was = *pressed_;
  pressed_.reset();
  if (!dragging_) {
    session_->select(QString::fromStdString(was.id));
    return;
  }
  const std::vector<OperationRequest> operations = std::move(operations_);
  if (!rejection_.isEmpty()) emit session_->message(rejection_);
  // The edit replaces the preview in one step, so nothing jumps back in between.
  if (!operations.empty()) session_->edit(operations);
  end_drag();
}

void TimelineController::cancel() { end_drag(); }

void TimelineController::end_drag() {
  pressed_.reset();
  dragging_ = false;
  operations_.clear();
  ghost_.clear();
  rejection_.clear();
  if (session_) session_->show_drag(std::nullopt);
  emit dragChanged();
}

// --- the playhead ---

void TimelineController::scrub(double x) {
  if (!session_) return;
  session_->pause();
  session_->seek(scrub_time(to_ms(x, px_per_second_), session_->duration(), snap(false)));
}

// --- files from the library ---

bool TimelineController::dragMedia(const QString& asset_id, double x, double y) {
  if (!session_ || session_->proposed()) return false;
  const Destination place = destination(y);
  show(media_drop(session_->document(), session_->context(), asset_id.toStdString(),
                  to_ms(std::max(x, 0.0), px_per_second_), place, snap(true)),
       place);
  return !operations_.empty();
}

void TimelineController::dropMedia() {
  if (!session_) return;
  const std::vector<OperationRequest> operations = std::move(operations_);
  if (!rejection_.isEmpty()) emit session_->message(rejection_);
  if (!operations.empty()) {
    const auto applied = session_->edit(operations);
    if (applied && !applied->front().created_ids.empty()) {
      session_->select(QString::fromStdString(applied->front().created_ids.back()));
    }
  }
  end_drag();
}

}  // namespace editor
