#include "app/playback_test/player_controller.hpp"

#include <QFileInfo>
#include <QPointer>
#include <algorithm>
#include <exception>

namespace editor {

PlayerController::PlayerController(QObject* parent) : QObject(parent) {
  timer_.setInterval(33);
  connect(&timer_, &QTimer::timeout, this, &PlayerController::tick);
}

PlayerController::~PlayerController() = default;

void PlayerController::open(const QUrl& file) {
  const QString path = file.isLocalFile() ? file.toLocalFile() : file.toString();
  try {
    // The decoding thread calls this, so it only asks the UI thread for a new picture.
    auto player = std::make_shared<Player>(path.toStdString(), [view = QPointer(view_)] {
      QMetaObject::invokeMethod(
          qApp,
          [view] {
            if (view) view->update();
          },
          Qt::QueuedConnection);
    });
    timer_.stop();
    if (view_) view_->set_player(player);
    player_ = std::move(player);
    title_ = QFileInfo(path).fileName();
    set_error({});
  } catch (const std::exception& error) {
    set_error(QString::fromUtf8(error.what()));
    return;
  }
  emit fileChanged();
  emit playingChanged();
  emit positionChanged();
}

double PlayerController::aspect() const {
  if (!player_) return 16.0 / 9;
  return static_cast<double>(player_->facts().width) / player_->facts().height;
}

void PlayerController::toggle() {
  if (!player_) return;
  try {
    if (player_->playing()) {
      player_->pause();
      timer_.stop();
    } else {
      player_->play();
      timer_.start();
    }
  } catch (const std::exception& error) {
    set_error(QString::fromUtf8(error.what()));
  }
  if (view_) view_->update();
  emit playingChanged();
  emit positionChanged();
}

void PlayerController::seek(qint64 ms) {
  if (!player_) return;
  player_->seek(ms * 1000);
  if (view_) view_->update();
  emit positionChanged();
}

void PlayerController::step(int frames) {
  if (!player_) return;
  if (player_->playing()) toggle();
  const Rate rate = player_->rate();
  const std::int64_t frame = frame_at(player_->position_us(), rate) + frames;
  player_->seek(frame_time_us(std::max<std::int64_t>(frame, 0), rate));
  if (view_) view_->update();
  emit positionChanged();
}

void PlayerController::tick() {
  if (!player_) return;
  if (!player_->video().error().empty()) {
    set_error(QString::fromStdString(player_->video().error()));
  }
  if (player_->position_us() >= player_->duration_us()) {
    toggle();
    return;
  }
  emit positionChanged();
}

void PlayerController::set_error(const QString& text) {
  if (error_ == text) return;
  error_ = text;
  emit errorChanged();
}

}  // namespace editor
