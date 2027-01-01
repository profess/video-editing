// What the pointer does on the timeline: selecting, dragging, trimming, scrubbing and dropping.
#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QObject>
#include <QPointer>
#include <QVariantMap>
#include <optional>
#include <string>
#include <vector>

#include "app/editor/editor_session.hpp"
#include "timeline/layout.hpp"

namespace editor {

/// Positions are those of timeline/layout.hpp. The track area owns the pointer, not the clips,
/// because a clip that moves to another row is made anew.
class TimelineController : public QObject {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(editor::EditorSession* session READ session WRITE set_session NOTIFY sessionChanged)
  Q_PROPERTY(double pxPerSecond READ px_per_second NOTIFY zoomChanged)
  /// Width of the visible part. Zooming out stops where the whole project fits.
  Q_PROPERTY(double viewWidth MEMBER view_width_ NOTIFY viewWidthChanged)
  Q_PROPERTY(bool snapping MEMBER snapping_ NOTIFY snappingChanged)
  Q_PROPERTY(double contentWidth READ content_width NOTIFY contentWidthChanged)
  /// Time between two labels of the ruler.
  Q_PROPERTY(qint64 tickMs READ tick_ms NOTIFY zoomChanged)
  Q_PROPERTY(int rowHeight READ row_height CONSTANT)
  Q_PROPERTY(int zoneHeight READ zone_height CONSTANT)
  /// The item being dragged, or empty.
  Q_PROPERTY(QString draggedId READ dragged_id NOTIFY dragChanged)
  /// Where a new track would get the dragged clip: `kind`, `startMs`, `durationMs`, `label`. Empty
  /// if the pointer is not there.
  Q_PROPERTY(QVariantMap ghost READ ghost NOTIFY dragChanged)
  /// Why the drag can't end here, or empty.
  Q_PROPERTY(QString rejection READ rejection NOTIFY dragChanged)

 public:
  using QObject::QObject;

  Q_INVOKABLE void press(double x, double y);
  /// `shift` turns a trim into a ripple trim. With `overwrite` a moved clip replaces what lies
  /// there.
  Q_INVOKABLE void move(double x, double y, bool shift, bool overwrite = false);
  /// A click selects: with `toggle` one more, or one less; with `range` all up to there. On the
  /// item that is selected already it selects the next one under the pointer.
  Q_INVOKABLE void release(bool toggle = false, bool range = false);
  Q_INVOKABLE void cancel();
  /// What the pointer would do here: "trim", "move" or "".
  Q_INVOKABLE QString actionAt(double x, double y) const;

  /// Moves the playhead there and pauses.
  Q_INVOKABLE void scrub(double x);
  Q_INVOKABLE void zoom(double factor);

  /// A file from the library is over the timeline. Returns whether it can be dropped.
  Q_INVOKABLE bool dragMedia(const QString& asset_id, double x, double y, bool overwrite = false);
  Q_INVOKABLE void dropMedia();

  EditorSession* session() const { return session_; }
  void set_session(EditorSession* session);
  double px_per_second() const { return px_per_second_; }
  double content_width() const;
  qint64 tick_ms() const { return tick_step(px_per_second_); }
  int row_height() const { return kRowHeight; }
  int zone_height() const { return kZoneHeight; }
  QString dragged_id() const;
  QVariantMap ghost() const { return ghost_; }
  QString rejection() const { return rejection_; }

 signals:
  void sessionChanged();
  void zoomChanged();
  void viewWidthChanged();
  void snappingChanged();
  void contentWidthChanged();
  void dragChanged();

 private:
  /// What the pointer means: the only selected item if it is there too, so that one below another
  /// can be dragged.
  std::optional<Hit> under(double x, double y) const;
  SnapContext snap(bool to_playhead, const std::string& excluded = {}) const;
  void show(DragResult result, const Destination& destination);
  void end_drag();

  QPointer<EditorSession> session_;
  double px_per_second_ = 40;
  double view_width_ = 0;
  bool snapping_ = true;

  std::optional<Hit> pressed_;
  double pressed_x_ = 0;
  double pressed_y_ = 0;
  bool dragging_ = false;
  std::vector<OperationRequest> operations_;
  QVariantMap ghost_;
  QString rejection_;
};

}  // namespace editor
