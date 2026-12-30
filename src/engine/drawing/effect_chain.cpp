#include "engine/drawing/effect_chain.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <utility>

#include "document/effects.hpp"
#include "engine/drawing/gpu_values.hpp"

namespace editor {
namespace {

/// Layout of `Block` in effect.vert and effect.frag (std140).
struct EffectBlock {
  std::array<float, 16> correction;
  std::array<float, 4> canvas;
  std::array<float, 4> place;
  std::array<float, 4> turn;
  std::array<float, 4> values;
  std::array<std::int32_t, 4> which;
};

using Binding = QRhiShaderResourceBinding;

}  // namespace

EffectChain::EffectChain(QRhi* rhi) : rhi_(rhi) {
  sampler_.reset(rhi_->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::None,
                                  QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge));
  sampler_->create();
}

void EffectChain::begin_frame(QSize size) {
  if (size != size_) {
    size_ = size;
    slots_.clear();
    passes_.clear();
  }
  std::erase_if(slots_, [](const Slot& slot) { return !slot.used; });
  for (Slot& slot : slots_) slot.taken = slot.used = false;
  passes_.resize(std::min(passes_.size(), passes_used_));
  passes_used_ = 0;
}

std::shared_ptr<WorkPicture> EffectChain::take() {
  auto slot = std::ranges::find(slots_, false, &Slot::taken);
  if (slot == slots_.end()) {
    auto picture = std::make_shared<WorkPicture>();
    picture->texture.reset(
        rhi_->newTexture(QRhiTexture::RGBA16F, size_, 1, QRhiTexture::RenderTarget));
    if (!picture->texture->create()) throw std::runtime_error("no room for a clip's effects");
    picture->target.reset(
        rhi_->newTextureRenderTarget({QRhiColorAttachment(picture->texture.get())}));
    if (!pass_) pass_.reset(picture->target->newCompatibleRenderPassDescriptor());
    picture->target->setRenderPassDescriptor(pass_.get());
    if (!picture->target->create()) throw std::runtime_error("no room for a clip's effects");
    slot = slots_.insert(slots_.end(), Slot{.picture = std::move(picture)});
  }
  slot->taken = slot->used = true;
  return slot->picture;
}

void EffectChain::give_back(const std::shared_ptr<WorkPicture>& picture) {
  std::ranges::find(slots_, picture, &Slot::picture)->taken = false;
}

EffectChain::Pass& EffectChain::next_pass(const std::shared_ptr<WorkPicture>& picture,
                                          const std::shared_ptr<WorkPicture>& before) {
  if (passes_used_ == passes_.size()) passes_.emplace_back();
  Pass& pass = passes_[passes_used_++];
  if (pass.picture == picture && pass.before == before) return pass;
  pass.picture = picture;
  pass.before = before;
  if (!pass.block) {
    pass.block.reset(
        rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(EffectBlock)));
    pass.block->create();
  }
  pass.bindings.reset(rhi_->newShaderResourceBindings());
  pass.bindings->setBindings(
      {Binding::uniformBuffer(0, Binding::VertexStage | Binding::FragmentStage, pass.block.get()),
       Binding::sampledTexture(1, Binding::FragmentStage, picture->texture.get(), sampler_.get()),
       Binding::sampledTexture(2, Binding::FragmentStage, before->texture.get(), sampler_.get())});
  pass.bindings->create();
  return pass;
}

void EffectChain::make_pipeline(QRhiShaderResourceBindings* bindings) {
  pipeline_.reset(rhi_->newGraphicsPipeline());
  pipeline_->setTopology(QRhiGraphicsPipeline::TriangleStrip);
  pipeline_->setShaderStages(
      {{QRhiShaderStage::Vertex, load_shader(QStringLiteral("effect.vert.qsb"))},
       {QRhiShaderStage::Fragment, load_shader(QStringLiteral("effect.frag.qsb"))}});
  pipeline_->setVertexInputLayout({});
  pipeline_->setShaderResourceBindings(bindings);
  pipeline_->setRenderPassDescriptor(pass_.get());
  pipeline_->create();
}

std::shared_ptr<WorkPicture> EffectChain::apply(std::shared_ptr<WorkPicture> picture,
                                                const LayerPicture& layer,
                                                const PreviewFrame& frame,
                                                QRhiCommandBuffer* commands) {
  const Placement& at = layer.place;
  const double scale = static_cast<double>(size_.width()) / frame.width;
  const double turn = at.rotation * std::numbers::pi / 180;
  EffectBlock block{.correction = values(rhi_->clipSpaceCorrMatrix()),
                    .canvas = floats(size_.width(), size_.height(), layer.source_ms / 1000, 0),
                    .place = floats(at.centre_x * scale, at.centre_y * scale, at.width * scale,
                                    at.height * scale),
                    .turn = floats(std::cos(turn), std::sin(turn), 0, 0),
                    .values = {},
                    .which = {}};
  for (const Effect& effect : layer.effects) {
    const EffectKind& kind = kind_of(effect);
    const EffectValues given = values_of(effect);
    block.values = floats(given.amount / 100.0, given.size / 100.0,
                          given.angle * std::numbers::pi / 180, given.hue);
    const std::shared_ptr<WorkPicture> before = picture;
    // Only the last of three passes mixes its result with the picture from before the effect.
    const bool keeps_before = kind.passes > 2;
    for (int number = 0; number < kind.passes; ++number) {
      const std::shared_ptr<WorkPicture> next = take();
      const Pass& pass = next_pass(picture, keeps_before ? before : picture);
      if (!pipeline_) make_pipeline(pass.bindings.get());
      block.which = {kind.code, number, 0, 0};
      // In a batch of its own: one for the main pass would come too late.
      QRhiResourceUpdateBatch* updates = rhi_->nextResourceUpdateBatch();
      updates->updateDynamicBuffer(pass.block.get(), 0, sizeof block, &block);
      commands->beginPass(next->target.get(), QColor(0, 0, 0, 0), {1.0F, 0}, updates);
      commands->setGraphicsPipeline(pipeline_.get());
      commands->setViewport(
          {0, 0, static_cast<float>(size_.width()), static_cast<float>(size_.height())});
      commands->setShaderResources(pass.bindings.get());
      commands->draw(4);
      commands->endPass();
      if (!keeps_before || picture != before) give_back(picture);
      picture = next;
    }
    if (keeps_before) give_back(before);
  }
  return picture;
}

}  // namespace editor
