// What the window's controls bind to: opening a file, playing, and the playhead.
#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QObject>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <memory>

#include "engine/playback_test/player.hpp"
#include "engine/playback_test/video_item.hpp"

namespace editor {

class PlayerController : public QObject {
  Q_OBJECT
  QML_ELEMENT
  Q_PROPERTY(editor::VideoItem* view MEMBER view_ NOTIFY viewChanged)
  Q_PROPERTY(QString title READ title NOTIFY fileChanged)
  Q_PROPERTY(QString error READ error NOTIFY errorChanged)
  Q_PROPERTY(double aspect READ aspect NOTIFY fileChanged)
  Q_PROPERTY(qint64 durationMs READ duration_ms NOTIFY fileChanged)
  Q_PROPERTY(qint64 positionMs READ position_ms NOTIFY positionChanged)
  Q_PROPERTY(bool playing READ playing NOTIFY playingChanged)

 public:
  explicit PlayerController(QObject* parent = nullptr);
  ~PlayerController() override;

  Q_INVOKABLE void open(const QUrl& file);
  Q_INVOKABLE void toggle();
  Q_INVOKABLE void seek(qint64 ms);
  /// Moves by whole frames; pauses.
  Q_INVOKABLE void step(int frames);

  QString title() const { return title_; }
  QString error() const { return error_; }
  double aspect() const;
  qint64 duration_ms() const { return player_ ? player_->facts().duration_ms : 0; }
  qint64 position_ms() const { return player_ ? player_->position_us() / 1000 : 0; }
  bool playing() const { return player_ && player_->playing(); }

  VideoItem* view() const { return view_; }
  Player* player() const { return player_.get(); }

 signals:
  void viewChanged();
  void fileChanged();
  void errorChanged();
  void positionChanged();
  void playingChanged();

 private:
  void tick();
  void set_error(const QString& text);

  VideoItem* view_ = nullptr;
  std::shared_ptr<Player> player_;
  QString title_;
  QString error_;
  QTimer timer_;
};

}  // namespace editor
