// How loud a clip's sound is, drawn on the clip (plan 22 §4.6).
#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QMetaObject>
#include <QPointer>
#include <QQuickPaintedItem>
#include <vector>

#include "app/editor/editor_session.hpp"

namespace editor {

/// Shows the clip from `viewFrom` to `viewTo`, in pixels from its start. It is only as wide as
/// that, because a long clip at a large zoom would need too large a picture.
class WaveformItem : public QQuickPaintedItem {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(editor::EditorSession* session READ session WRITE set_session NOTIFY changed)
  Q_PROPERTY(QString clipId MEMBER clip_id_ NOTIFY changed)
  /// Where the clip starts on the timeline.
  Q_PROPERTY(double startMs MEMBER start_ms_ NOTIFY changed)
  Q_PROPERTY(double pxPerSecond MEMBER px_per_second_ NOTIFY changed)
  Q_PROPERTY(double viewFrom MEMBER view_from_ NOTIFY changed)
  Q_PROPERTY(double viewTo MEMBER view_to_ NOTIFY changed)
  /// It isn't heard.
  Q_PROPERTY(bool silent MEMBER silent_ NOTIFY changed)

 public:
  explicit WaveformItem(QQuickItem* parent = nullptr);

  void paint(QPainter* painter) override;

  EditorSession* session() const { return session_; }
  void set_session(EditorSession* session);

 signals:
  void changed();

 protected:
  /// Reads the values here, on the UI thread; `paint` may run on another one.
  void updatePolish() override;
  void itemChange(ItemChange change, const ItemChangeData& data) override;

 private:
  QPointer<EditorSession> session_;
  QString clip_id_;
  double start_ms_ = 0;
  double px_per_second_ = 40;
  double view_from_ = 0;
  double view_to_ = 0;
  bool silent_ = false;
  std::vector<float> levels_;
};

}  // namespace editor
