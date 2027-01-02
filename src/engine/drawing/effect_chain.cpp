#include "engine/drawing/effect_chain.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <utility>

#include "document/effects.hpp"
#include "document/masks.hpp"
#include "engine/drawing/gpu_values.hpp"

namespace editor {

/// Layout of `Block` in effect.vert and effect.frag (std140).
struct EffectBlock {
  std::array<float, 16> correction;
  std::array<float, 4> canvas;
  std::array<float, 4> place;
  std::array<float, 4> turn;
  std::array<float, 4> values;
  std::array<std::int32_t, 4> which;
  std::array<std::array<float, 4>, kMaxAreas> area;
  std::array<std::array<float, 4>, kMaxAreas> area_more;
  std::array<float, 4> mask;
  std::array<float, 4> part;
};

namespace {

using Binding = QRhiShaderResourceBinding;

/// Gives the block a mask. `scale`: target pixels per canvas pixel.
void set_mask(EffectBlock& block, const MaskNow& mask, const Placement& at, double scale) {
  const double width = at.width * scale;
  const double height = at.height * scale;
  const std::size_t count = std::min(mask.areas.size(), kMaxAreas);
  for (std::size_t i = 0; i < count; ++i) {
    const AreaNow& area = mask.areas[i];
    const double turn = area.rotation * std::numbers::pi / 180;
    const double w = area.width * width;
    const double h = area.height * height;
    block.area[i] = floats((area.x - 0.5) * width, (area.y - 0.5) * height, w / 2, h / 2);
    block.area_more[i] =
        floats(std::cos(turn), std::sin(turn), area.corner * std::min(w, h), area.ellipse ? 1 : 0);
  }
  block.mask = floats(static_cast<double>(count), std::max(1.0, mask.feather * height),
                      mask.inverted ? 1 : 0, 1);
  if (mask.person) block.mask[0] = -1;
  block.part = floats(at.left, at.top, at.across, at.down);
}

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
                                          const std::shared_ptr<WorkPicture>& before,
                                          const PersonTexture& person) {
  if (passes_used_ == passes_.size()) passes_.emplace_back();
  Pass& pass = passes_[passes_used_++];
  if (pass.picture == picture && pass.before == before && pass.person.owner == person.owner) {
    return pass;
  }
  pass.picture = picture;
  pass.before = before;
  pass.person = person;
  if (!pass.block) {
    pass.block.reset(
        rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(EffectBlock)));
    pass.block->create();
  }
  pass.bindings.reset(rhi_->newShaderResourceBindings());
  pass.bindings->setBindings(
      {Binding::uniformBuffer(0, Binding::VertexStage | Binding::FragmentStage, pass.block.get()),
       Binding::sampledTexture(1, Binding::FragmentStage, picture->texture.get(), sampler_.get()),
       Binding::sampledTexture(2, Binding::FragmentStage, before->texture.get(), sampler_.get()),
       Binding::sampledTexture(3, Binding::FragmentStage, person.texture, sampler_.get())});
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

std::shared_ptr<WorkPicture> EffectChain::draw(const EffectBlock& block,
                                               const std::shared_ptr<WorkPicture>& picture,
                                               const std::shared_ptr<WorkPicture>& before,
                                               const PersonTexture& person,
                                               QRhiCommandBuffer* commands) {
  const std::shared_ptr<WorkPicture> next = take();
  const Pass& pass = next_pass(picture, before, person);
  if (!pipeline_) make_pipeline(pass.bindings.get());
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
  return next;
}

std::shared_ptr<WorkPicture> EffectChain::apply(std::shared_ptr<WorkPicture> picture,
                                                const LayerPicture& layer,
                                                const PreviewFrame& frame,
                                                QRhiCommandBuffer* commands,
                                                const PersonTexture& person) {
  if (!black_) {
    black_.reset(rhi_->newTexture(QRhiTexture::R8, QSize(1, 1)));
    black_->create();
    QRhiResourceUpdateBatch* updates = rhi_->nextResourceUpdateBatch();
    const QByteArray pixel(1, '\0');
    updates->uploadTexture(
        black_.get(), QRhiTextureUploadEntry(0, 0, QRhiTextureSubresourceUploadDescription(pixel)));
    commands->resourceUpdate(updates);
  }
  const PersonTexture nobody{black_, black_.get()};
  const auto person_for = [&](const std::optional<MaskNow>& mask) -> const PersonTexture& {
    return mask && mask->person && person.texture ? person : nobody;
  };
  const Placement& at = layer.place;
  const double scale = static_cast<double>(size_.width()) / frame.width;
  const double turn = at.rotation * std::numbers::pi / 180;
  const EffectBlock usual{
      .correction = values(rhi_->clipSpaceCorrMatrix()),
      .canvas = floats(size_.width(), size_.height(), layer.source_ms / 1000, 0),
      .place =
          floats(at.centre_x * scale, at.centre_y * scale, at.width * scale, at.height * scale),
      .turn = floats(std::cos(turn), std::sin(turn), 0, 0),
      .values = {},
      .which = {},
      .area = {},
      .area_more = {},
      .mask = {},
      .part = {}};
  if (layer.mask) {
    EffectBlock block = usual;
    set_mask(block, *layer.mask, at, scale);
    const std::shared_ptr<WorkPicture> whole = picture;
    picture = draw(block, whole, whole, person_for(layer.mask), commands);
    give_back(whole);
  }
  for (const LayerEffect& effect : layer.effects) {
    EffectBlock block = usual;
    const EffectValues& given = effect.values;
    block.values = floats(given.amount / 100.0, given.size / 100.0,
                          given.angle * std::numbers::pi / 180, given.hue);
    const std::shared_ptr<WorkPicture> before = picture;
    const int passes = effect.kind->passes;
    // The last of three passes, and that of an effect with a mask, mixes its result with the
    // picture from before the effect.
    const bool keeps_before = passes > 2 || effect.mask;
    for (int number = 0; number < passes; ++number) {
      block.which = {effect.kind->code, number, 0, 0};
      if (effect.mask && number + 1 == passes) set_mask(block, *effect.mask, at, scale);
      const std::shared_ptr<WorkPicture> next =
          draw(block, picture, keeps_before ? before : picture,
               number + 1 == passes ? person_for(effect.mask) : nobody, commands);
      if (!keeps_before || picture != before) give_back(picture);
      picture = next;
    }
    if (keeps_before) give_back(before);
  }
  return picture;
}

}  // namespace editor
