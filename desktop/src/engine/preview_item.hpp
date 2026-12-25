// The QML item that shows the project at the playhead.
#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QQuickRhiItem>
#include <memory>

#include "engine/preview.hpp"

namespace editor {

/// Its shape should be the project's; the picture fills it.
class PreviewItem : public QQuickRhiItem {
  Q_OBJECT
  QML_ELEMENT
 public:
  explicit PreviewItem(QQuickItem* parent = nullptr) : QQuickRhiItem(parent) {}
  void set_preview(std::shared_ptr<Preview> preview);

 protected:
  QQuickRhiItemRenderer* createRenderer() override;

 private:
  friend class PreviewRenderer;
  std::shared_ptr<Preview> preview_;
};

}  // namespace editor
