#include "app/editor/waveform_item.hpp"

#include <QPainter>
#include <cmath>

namespace editor {
namespace {

/// Of one bar, in pixels.
constexpr int kBar = 2;

}  // namespace

WaveformItem::WaveformItem(QQuickItem* parent) : QQuickPaintedItem(parent) {
  connect(this, &WaveformItem::changed, this, &QQuickItem::polish);
}

void WaveformItem::set_session(EditorSession* session) {
  if (session_ == session) return;
  if (session_) {
    session_->disconnect(this);
    session_->library()->disconnect(this);
  }
  session_ = session;
  if (session_) {
    // A slip changes neither start nor length.
    connect(session_, &EditorSession::documentChanged, this, &QQuickItem::polish);
    connect(session_->library(), &MediaLibrary::footageChanged, this, &QQuickItem::polish);
  }
  emit changed();
}

void WaveformItem::itemChange(ItemChange change, const ItemChangeData& data) {
  if (change == ItemVisibleHasChanged && data.boolValue) polish();
  QQuickPaintedItem::itemChange(change, data);
}

void WaveformItem::updatePolish() {
  if (!isVisible()) return;
  levels_.clear();
  const int count = static_cast<int>(std::ceil((view_to_ - view_from_) / kBar));
  if (session_ && count > 0) {
    const auto time = [&](double px) {
      return static_cast<Ms>(std::llround(start_ms_ + px * 1000 / px_per_second_));
    };
    levels_ = session_->levels_of(clip_id_.toStdString(), time(view_from_),
                                  time(view_from_ + count * kBar), count);
  }
  update();
}

void WaveformItem::paint(QPainter* painter) {
  const QColor colour = silent_ ? QColor(160, 160, 160, 90) : QColor(255, 255, 255, 90);
  for (std::size_t i = 0; i < levels_.size(); ++i) {
    const double bar = levels_[i] * height();
    if (bar <= 0) continue;
    painter->fillRect(QRectF(static_cast<double>(i) * kBar, height() - bar, kBar - 0.5, bar),
                      colour);
  }
}

}  // namespace editor
