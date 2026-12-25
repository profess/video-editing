// The QML item that shows a player's picture, drawn by the GPU.
#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QQuickRhiItem>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#include "engine/playback_test/player.hpp"

namespace editor {

/// What was drawn, for measuring. The times are seconds of `SoundOutput::now`.
struct Drawn {
  std::int64_t us = 0;  // the picture's own time in the file
  double at = 0;        // when it was handed to the screen; 0 if not yet
  int number = -1;      // read from the drawn picture, -1 if not (yet) readable
  bool flash = false;   // the middle of the picture is white
};

class DrawnLog {
 public:
  std::size_t add(std::int64_t us);
  void set_marks(std::size_t round, std::size_t index, int number, bool flash);
  /// Everything added so far is on the screen now.
  void presented();
  /// Forgets all. Marks that arrive late for older entries are ignored.
  void clear();
  std::vector<Drawn> entries() const;
  std::size_t round() const;

 private:
  mutable std::mutex mutex_;
  std::vector<Drawn> entries_;
  std::size_t round_ = 0;
};

class VideoItem : public QQuickRhiItem {
  Q_OBJECT
  QML_ELEMENT
 public:
  explicit VideoItem(QQuickItem* parent = nullptr);
  void set_player(std::shared_ptr<Player> player);
  /// Records every new picture from now on, and reads its marks back.
  void set_log(std::shared_ptr<DrawnLog> log);

 protected:
  QQuickRhiItemRenderer* createRenderer() override;

 private:
  friend class VideoRenderer;
  std::shared_ptr<Player> player_;
  std::shared_ptr<DrawnLog> log_;
};

}  // namespace editor
