#include "app/editor/timeline_controller.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace editor {
namespace {

/// Zooming out goes this far, or further if only then the whole project fits.
constexpr double kMinZoom = 5;
constexpr double kMaxZoom = 400;
/// Room after the last clip.
constexpr Ms kTail = 10'000;
/// Smaller movements are clicks.
constexpr double kClickPx = 3;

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
  double least = kMinZoom;
  if (session_ && view_width_ > 0) {
    const auto all = static_cast<double>(session_->duration() + kTail);
    least = std::min(least, view_width_ * 1000 / all);
  }
  const double next = std::clamp(px_per_second_ * factor, least, kMaxZoom);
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
        to_playhead ? std::optional<Ms>(session_->playback()->playhead_ms()) : std::nullopt,
        excluded);
  }
  return context;
}

std::optional<Hit> TimelineController::under(double x, double y) const {
  const std::vector<Hit> hits = hits_at(session_->document(), x, y, px_per_second_);
  if (hits.empty()) return std::nullopt;
  const QStringList selected = session_->selected_ids();
  // Only items of overlay tracks can lie over each other.
  if (hits.front().kind != ItemKind::clip && selected.size() == 1) {
    const auto same = std::ranges::find(hits, selected.front().toStdString(), &Hit::id);
    if (same != hits.end()) return *same;
  }
  return hits.front();
}

QString TimelineController::actionAt(double x, double y) const {
  if (!session_) return {};
  const std::optional<Hit> hit = under(x, y);
  if (!hit) return {};
  return hit->drag == DragKind::move ? QStringLiteral("move") : QStringLiteral("trim");
}

QString TimelineController::dragged_id() const {
  return dragging_ && pressed_ ? QString::fromStdString(pressed_->id) : QString();
}

// --- pressing and dragging ---

void TimelineController::press(double x, double y) {
  if (!session_) return;
  end_drag();
  pressed_ = under(x, y);
  pressed_x_ = x;
  pressed_y_ = y;
  if (pressed_) return;
  session_->select({});
  scrub(x);
}

void TimelineController::move(double x, double y, bool shift, bool overwrite) {
  if (!session_ || !pressed_ || session_->proposed()) return;
  if (!dragging_ && std::hypot(x - pressed_x_, y - pressed_y_) < kClickPx) return;
  if (!dragging_) {
    dragging_ = true;
    session_->select(QString::fromStdString(pressed_->id));
  }
  const Ms delta = to_ms(x, px_per_second_) - to_ms(pressed_x_, px_per_second_);
  const Destination place = destination_at(session_->document(), y);
  const SnapContext context = snap(true, pressed_->id);
  const ProjectDocument& document = session_->document();
  const auto& [id, kind, drag] = *pressed_;
  const EditContext edit = session_->context();
  show(kind == ItemKind::clip
           ? clip_drag(document, edit, id, drag, delta, shift, place, context, overwrite)
       : kind == ItemKind::text ? text_drag(document, edit, id, drag, delta, place, context)
                                : shape_drag(document, edit, id, drag, delta, place, context),
       drag == DragKind::move ? place : Destination{});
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

void TimelineController::release(bool toggle, bool range) {
  if (!session_ || !pressed_) return;
  const Hit was = *pressed_;
  pressed_.reset();
  if (!dragging_) {
    const QString id = QString::fromStdString(was.id);
    if (toggle) {
      session_->toggleSelected(id);
    } else if (range) {
      session_->selectTo(id);
    } else if (was.kind != ItemKind::clip && session_->selected_ids() == QStringList{id}) {
      const std::vector<Hit> hits =
          hits_at(session_->document(), pressed_x_, pressed_y_, px_per_second_);
      const auto same = std::ranges::find(hits, was.id, &Hit::id);
      if (same == hits.end()) return;
      const Hit& next = same + 1 == hits.end() ? hits.front() : *(same + 1);
      session_->select(QString::fromStdString(next.id));
    } else {
      session_->select(id);
    }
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
  session_->playback()->pause();
  session_->playback()->seek(
      scrub_time(to_ms(x, px_per_second_), session_->duration(), snap(false)));
}

// --- files from the library ---

bool TimelineController::dragMedia(const QString& asset_id, double x, double y, bool overwrite) {
  if (!session_ || session_->proposed()) return false;
  const Destination place = destination_at(session_->document(), y);
  show(media_drop(session_->document(), session_->context(), asset_id.toStdString(),
                  to_ms(std::max(x, 0.0), px_per_second_), place, snap(true), overwrite),
       place);
  return !operations_.empty();
}

void TimelineController::dropMedia() {
  if (!session_) return;
  const std::vector<OperationRequest> operations = std::move(operations_);
  if (!rejection_.isEmpty()) emit session_->message(rejection_);
  if (!operations.empty()) {
    const auto applied = session_->edit(operations);
    if (applied) session_->select_first(*applied);
  }
  end_drag();
}

}  // namespace editor
