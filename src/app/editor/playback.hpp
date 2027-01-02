// Playing the open project: the playhead, the preview, and what is wrong with the picture.
#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QObject>
#include <QPointer>
#include <QTimer>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "engine/preview.hpp"
#include "engine/preview_item.hpp"
#include "project/media_entry.hpp"

namespace editor {

class Playback : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("made by EditorSession")
  Q_PROPERTY(qint64 playheadMs READ playhead_ms NOTIFY playheadChanged)
  Q_PROPERTY(bool playing READ playing NOTIFY playingChanged)
  /// What is wrong with the picture, or empty.
  Q_PROPERTY(QString note READ note NOTIFY noteChanged)

 public:
  explicit Playback(QObject* parent = nullptr);
  ~Playback() override;

  /// The item that draws the preview.
  Q_INVOKABLE void setView(editor::PreviewItem* view);
  Q_INVOKABLE void seek(qint64 ms);
  /// Moves by whole frames; pauses.
  Q_INVOKABLE void step(int frames);
  Q_INVOKABLE void togglePlaying();
  Q_INVOKABLE void pause();

  /// What to play. With solo tracks only those are seen and heard, but the length stays that of
  /// the whole document.
  void show(const ProjectDocument& document, const std::set<std::string>& solo,
            const std::vector<MediaEntry>& media, MadeByClip made = {});
  /// After `show`: moves the playhead back if it is behind the end.
  void stay_inside();

  /// See Preview::watch.
  void watch(std::function<void(std::int64_t frame, bool exact)> on_frame) {
    preview_->watch(std::move(on_frame));
  }

  qint64 playhead_ms() const { return playhead_; }
  bool playing() const { return preview_->playing(); }
  bool falling_behind() const { return preview_->falling_behind(); }
  QString note() const { return note_; }

 signals:
  void playheadChanged();
  void playingChanged();
  void noteChanged();
  /// For the user, for a few seconds.
  void message(const QString& text);

 private:
  int fps() const { return fps_of(document_); }
  Ms duration() const { return duration_ms(document_); }
  void set_playhead(Ms at);
  void update_note();
  void tick();

  ProjectDocument document_;
  std::vector<MediaEntry> media_;
  Ms playhead_ = 0;
  QString note_;
  QTimer timer_;
  QPointer<PreviewItem> view_;
  std::shared_ptr<Preview> preview_;  // shared with the view
};

/// Where the files are that are not missing.
MediaFiles files_of(const std::vector<MediaEntry>& media);

}  // namespace editor
