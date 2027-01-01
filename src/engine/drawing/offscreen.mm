#include "engine/drawing/offscreen.hpp"

#include <rhi/qrhi.h>

#include <stdexcept>

#include "engine/drawing/frame_drawer.hpp"

namespace editor {

struct Offscreen::State {
  // In this order, because each needs those before it.
  std::unique_ptr<QRhi> rhi;
  std::unique_ptr<QRhiTexture> texture;
  std::unique_ptr<QRhiTextureRenderTarget> target;
  std::unique_ptr<QRhiRenderPassDescriptor> pass;
  std::unique_ptr<FrameDrawer> drawer;

  QByteArray draw(const PreviewFrame& frame);
};

Offscreen::Offscreen(int width, int height) : state_(std::make_unique<State>()) {
  State& s = *state_;
  QRhiMetalInitParams metal;
  s.rhi.reset(QRhi::create(QRhi::Metal, &metal));
  if (!s.rhi) throw std::runtime_error("the graphics processor can't be used");
  s.texture.reset(s.rhi->newTexture(QRhiTexture::RGBA8, QSize(width, height), 1,
                                    QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
  s.texture->create();
  s.target.reset(s.rhi->newTextureRenderTarget({QRhiColorAttachment(s.texture.get())}));
  s.pass.reset(s.target->newCompatibleRenderPassDescriptor());
  s.target->setRenderPassDescriptor(s.pass.get());
  if (!s.target->create()) throw std::runtime_error("the graphics processor has no room");
  s.drawer = std::make_unique<FrameDrawer>(s.rhi.get());
}

Offscreen::~Offscreen() = default;

QByteArray Offscreen::draw(const PreviewFrame& frame) {
  // Metal leaves objects behind that a thread without an event loop would never free.
  @autoreleasepool {
    return state_->draw(frame);
  }
}

QByteArray Offscreen::State::draw(const PreviewFrame& frame) {
  QRhiCommandBuffer* commands = nullptr;
  if (rhi->beginOffscreenFrame(&commands) != QRhi::FrameOpSuccess) {
    throw std::runtime_error("drawing a frame failed");
  }
  QRhiResourceUpdateBatch* updates = rhi->nextResourceUpdateBatch();
  drawer->prepare(frame, target.get(), updates, commands);
  commands->beginPass(target.get(), Qt::black, {1.0F, 0}, updates);
  drawer->draw(commands);
  QRhiReadbackResult result;
  QRhiResourceUpdateBatch* read = rhi->nextResourceUpdateBatch();
  read->readBackTexture(QRhiReadbackDescription(texture.get()), &result);
  commands->endPass(read);
  rhi->endOffscreenFrame();  // waits until the pixels are there
  if (result.data.isEmpty()) throw std::runtime_error("drawing a frame failed");
  return result.data;
}

int Offscreen::texts_painted() const { return state_->drawer->texts_painted(); }

}  // namespace editor
