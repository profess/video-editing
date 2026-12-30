#include "engine/playback_test/video_item.hpp"

#include <rhi/qrhi.h>

#include <QQuickWindow>
#include <deque>
#include <utility>

#include "engine/drawing/frame_drawer.hpp"

namespace editor {
namespace {

/// The number in the strip of blocks at the top (see make_playback_clips.sh), or -1.
int read_number(const QByteArray& row, int width) {
  const auto bright = [&](int block) {
    const int x = (2 * block + 1) * width / 32;
    return static_cast<unsigned char>(row[static_cast<qsizetype>(x) * 4 + 1]) > 128;
  };
  if (!bright(0) || bright(1)) return -1;
  int number = 0;
  for (int bit = 0; bit < 14; ++bit) number |= static_cast<int>(bright(bit + 2)) << bit;
  return number;
}

}  // namespace

class VideoRenderer : public QQuickRhiItemRenderer {
 protected:
  void initialize(QRhiCommandBuffer* /*commands*/) override {
    if (!drawer_) drawer_ = std::make_unique<FrameDrawer>(rhi());
  }

  void synchronize(QQuickRhiItem* item) override {
    auto* video = static_cast<VideoItem*>(item);
    log_ = video->log_;
    if (video->player_ != player_) {
      player_ = video->player_;
      picture_ = {};
    }
    // The next frame. The renderer's own update() would draw this one again without coming here.
    if (player_ && player_->playing())
      QMetaObject::invokeMethod(item, &QQuickItem::update, Qt::QueuedConnection);
    if (!player_) return;
    turn_ = player_->video().rotation();
    VideoSource::Shown shown = player_->current();
    if (shown.picture && shown.picture->pixels != picture_.pixels) {
      picture_ = std::move(*shown.picture);
      is_new_ = true;
    }
  }

  void render(QRhiCommandBuffer* commands) override {
    QRhiResourceUpdateBatch* updates = rhi()->nextResourceUpdateBatch();
    PreviewFrame frame{.width = 1, .height = 1};  // the picture fills the item
    if (picture_.pixels) frame.layers = {LayerPicture{placed({0, 0, 1, 1}), turn_, picture_}};
    drawer_->prepare(frame, renderTarget(), updates, commands);
    commands->beginPass(renderTarget(), Qt::black, {1.0F, 0}, updates);
    drawer_->draw(commands);
    commands->endPass(is_new_ && log_ ? read_marks() : nullptr);
    is_new_ = false;
  }

 private:
  /// Reads the number strip and the middle of the picture back from what was really drawn.
  QRhiResourceUpdateBatch* read_marks() {
    const QSize size = renderTarget()->pixelSize();
    const std::size_t index = log_->add(picture_.us);
    struct Marks {
      QRhiReadbackResult strip, middle;
      int arrived = 0;
    };
    auto marks = std::make_shared<Marks>();
    const auto arrived = [weak = std::weak_ptr(marks), log = log_, round = log_->round(), index,
                          width = size.width()] {
      const auto done = weak.lock();
      if (!done || ++done->arrived < 2) return;
      const auto bright = [&](int part) {
        return static_cast<unsigned char>(done->middle.data[part]) > 200;
      };
      log->set_marks(round, index, read_number(done->strip.data, width),
                     bright(0) && bright(1) && bright(2));
    };
    marks->strip.completed = arrived;
    marks->middle.completed = arrived;
    reads_.push_back(marks);
    if (reads_.size() > 8) reads_.pop_front();

    QRhiResourceUpdateBatch* updates = rhi()->nextResourceUpdateBatch();
    QRhiReadbackDescription strip(colorTexture());
    strip.setRect(QRect(0, size.height() / 24, size.width(), 1));
    updates->readBackTexture(strip, &marks->strip);
    QRhiReadbackDescription middle(colorTexture());
    middle.setRect(QRect(size.width() / 2, size.height() / 2, 1, 1));
    updates->readBackTexture(middle, &marks->middle);
    return updates;
  }

  std::shared_ptr<Player> player_;
  std::shared_ptr<DrawnLog> log_;
  Picture picture_;
  bool is_new_ = false;
  int turn_ = 0;
  std::unique_ptr<FrameDrawer> drawer_;
  std::deque<std::shared_ptr<void>> reads_;
};

std::size_t DrawnLog::add(std::int64_t us) {
  const std::scoped_lock lock(mutex_);
  entries_.push_back({.us = us});
  return entries_.size() - 1;
}

void DrawnLog::set_marks(std::size_t round, std::size_t index, int number, bool flash) {
  const std::scoped_lock lock(mutex_);
  if (round != round_) return;
  entries_[index].number = number;
  entries_[index].flash = flash;
}

void DrawnLog::presented() {
  const double now = SoundOutput::now();
  const std::scoped_lock lock(mutex_);
  for (auto entry = entries_.rbegin(); entry != entries_.rend() && entry->at == 0; ++entry) {
    entry->at = now;
  }
}

void DrawnLog::clear() {
  const std::scoped_lock lock(mutex_);
  entries_.clear();
  ++round_;
}

std::vector<Drawn> DrawnLog::entries() const {
  const std::scoped_lock lock(mutex_);
  return entries_;
}

std::size_t DrawnLog::round() const {
  const std::scoped_lock lock(mutex_);
  return round_;
}

VideoItem::VideoItem(QQuickItem* parent) : QQuickRhiItem(parent) {}

void VideoItem::set_player(std::shared_ptr<Player> player) {
  player_ = std::move(player);
  update();
}

void VideoItem::set_log(std::shared_ptr<DrawnLog> log) {
  log_ = std::move(log);
  if (log_) {
    connect(
        window(), &QQuickWindow::frameSwapped, this, [log = log_] { log->presented(); },
        Qt::DirectConnection);
  }
}

QQuickRhiItemRenderer* VideoItem::createRenderer() { return new VideoRenderer; }

}  // namespace editor
