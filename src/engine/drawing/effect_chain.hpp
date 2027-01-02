// Draws a clip's effects, each from one picture into the next. Used only by FrameDrawer.
#pragma once

#include <rhi/qrhi.h>

#include <memory>
#include <vector>

#include "engine/preview.hpp"

namespace editor {

struct EffectBlock;

/// A picture as large as the target, RGBA16F, colours multiplied by their opacity.
struct WorkPicture {
  std::unique_ptr<QRhiTexture> texture;
  std::unique_ptr<QRhiTextureRenderTarget> target;
};

/// The outline of the persons of a layer on the GPU.
struct PersonTexture {
  std::shared_ptr<void> owner;
  QRhiTexture* texture = nullptr;
};

class EffectChain {
 public:
  explicit EffectChain(QRhi* rhi);

  /// All pictures are free again. Those that the frame before didn't need are given back.
  void begin_frame(QSize size);
  /// A picture to draw into. It stays taken until `apply` has read it, or until the next frame.
  /// Throws std::runtime_error if there is no memory.
  std::shared_ptr<WorkPicture> take();
  /// The same for all work pictures.
  QRhiRenderPassDescriptor* pass() const { return pass_.get(); }

  /// Cuts out the layer's mask, draws its effects one after another and returns the last picture.
  /// Records passes, so no other pass may be open. `person` is only needed if a mask is one.
  std::shared_ptr<WorkPicture> apply(std::shared_ptr<WorkPicture> picture,
                                     const LayerPicture& layer, const PreviewFrame& frame,
                                     QRhiCommandBuffer* commands, const PersonTexture& person = {});

 private:
  struct Slot {
    std::shared_ptr<WorkPicture> picture;
    bool taken = false;
    bool used = false;  // in this frame
  };
  /// A pass by its number in the frame. Each has a block of its own, because a dynamic buffer holds
  /// one value per frame.
  struct Pass {
    std::shared_ptr<WorkPicture> picture, before;
    PersonTexture person;
    std::unique_ptr<QRhiBuffer> block;
    std::unique_ptr<QRhiShaderResourceBindings> bindings;
  };

  void give_back(const std::shared_ptr<WorkPicture>& picture);
  Pass& next_pass(const std::shared_ptr<WorkPicture>& picture,
                  const std::shared_ptr<WorkPicture>& before, const PersonTexture& person);
  /// Draws `picture` into a new one, as the block says. `picture` stays taken.
  std::shared_ptr<WorkPicture> draw(const EffectBlock& block,
                                    const std::shared_ptr<WorkPicture>& picture,
                                    const std::shared_ptr<WorkPicture>& before,
                                    const PersonTexture& person, QRhiCommandBuffer* commands);
  void make_pipeline(QRhiShaderResourceBindings* bindings);

  QRhi* rhi_;
  QSize size_;
  std::unique_ptr<QRhiSampler> sampler_;
  /// One black pixel, for passes without a person: every binding needs a texture.
  std::shared_ptr<QRhiTexture> black_;
  std::unique_ptr<QRhiRenderPassDescriptor> pass_;
  std::unique_ptr<QRhiGraphicsPipeline> pipeline_;
  std::vector<Slot> slots_;
  std::vector<Pass> passes_;
  std::size_t passes_used_ = 0;
};

}  // namespace editor
