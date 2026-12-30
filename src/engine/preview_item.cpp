#include "engine/preview_item.hpp"

#include <rhi/qrhi.h>

#include <utility>

#include "engine/drawing/frame_drawer.hpp"

namespace editor {

class PreviewRenderer : public QQuickRhiItemRenderer {
 protected:
  void initialize(QRhiCommandBuffer* /*commands*/) override {
    if (!drawer_) drawer_ = std::make_unique<FrameDrawer>(rhi());
  }

  /// The UI thread waits meanwhile.
  void synchronize(QQuickRhiItem* item) override {
    const auto& preview = static_cast<PreviewItem*>(item)->preview_;
    // The next frame. The renderer's own update() would draw this one again without coming here.
    if (preview && preview->playing())
      QMetaObject::invokeMethod(item, &QQuickItem::update, Qt::QueuedConnection);
    if (!preview) {
      frame_ = {};
      return;
    }
    PreviewFrame frame = preview->current();
    // While a file is being opened, the frame before stays instead of a black one.
    if (frame.complete || frame_.width == 0) frame_ = std::move(frame);
  }

  void render(QRhiCommandBuffer* commands) override {
    QRhiResourceUpdateBatch* updates = rhi()->nextResourceUpdateBatch();
    drawer_->prepare(frame_, renderTarget(), updates, commands);
    commands->beginPass(renderTarget(), Qt::black, {1.0F, 0}, updates);
    drawer_->draw(commands);
    commands->endPass();
  }

 private:
  std::unique_ptr<FrameDrawer> drawer_;
  PreviewFrame frame_;
};

void PreviewItem::set_preview(std::shared_ptr<Preview> preview) {
  preview_ = std::move(preview);
  update();
}

QQuickRhiItemRenderer* PreviewItem::createRenderer() { return new PreviewRenderer; }

}  // namespace editor
