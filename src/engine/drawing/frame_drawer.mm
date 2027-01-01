#include "engine/drawing/frame_drawer.hpp"

#include <CoreVideo/CoreVideo.h>
#include <Metal/Metal.h>
#include <rhi/qrhi.h>

#include <QMatrix4x4>
#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <list>
#include <numbers>
#include <utility>
#include <vector>

#include "document/text_style.hpp"
#include "engine/drawing/colour.hpp"
#include "engine/drawing/effect_chain.hpp"
#include "engine/drawing/gpu_values.hpp"
#include "engine/drawing/text_painter.hpp"

namespace editor {
namespace {

/// Layout of `Block` in video.vert and video.frag (std140).
struct VideoBlock {
  std::array<float, 16> correction;
  std::array<float, 16> to_rgb;
  std::array<float, 16> turn;
  std::array<float, 4> place;
  std::array<float, 4> source;
  std::array<float, 4> canvas;
  std::array<float, 4> more;
  std::array<float, 4> look;
  std::array<std::int32_t, 4> options;
};

/// Layout of `Block` in image.vert and image.frag.
struct ImageBlock {
  std::array<float, 16> correction;
  std::array<float, 4> place;
  std::array<float, 4> more;
  std::array<float, 4> turn;
};

/// A rotation of an image about a point, all in project pixels.
struct Turn {
  double degrees = 0;
  QPointF middle;
};

/// Texts that are kept although they are not in the frame, for when they come back.
constexpr std::size_t kSpareTexts = 16;

/// Maps a position in the shown picture to the one in the stored picture.
QMatrix4x4 turn_back(int degrees) {
  QMatrix4x4 matrix;
  matrix.translate(0.5F, 0.5F);
  matrix.rotate(static_cast<float>(-degrees), 0, 0, 1);
  matrix.translate(-0.5F, -0.5F);
  return matrix;
}

bool is_10_bit(CVPixelBufferRef buffer) {
  const OSType type = CVPixelBufferGetPixelFormatType(buffer);
  return type == kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange ||
         type == kCVPixelFormatType_420YpCbCr10BiPlanarFullRange;
}

using Binding = QRhiShaderResourceBinding;
constexpr auto kBothStages = Binding::VertexStage | Binding::FragmentStage;

/// A decoded picture on the GPU.
struct VideoPart {
  Picture picture;
  int bits = 8;
  std::array<CVMetalTextureRef, 2> planes{};
  std::array<std::unique_ptr<QRhiTexture>, 2> textures;
  std::unique_ptr<QRhiBuffer> block;
  std::unique_ptr<QRhiShaderResourceBindings> bindings;

  VideoPart() = default;
  VideoPart(const VideoPart&) = delete;
  VideoPart& operator=(const VideoPart&) = delete;
  ~VideoPart() {
    bindings.reset();
    for (auto& texture : textures) texture.reset();
    for (CVMetalTextureRef plane : planes) {
      if (plane) CFRelease(plane);
    }
  }
};

/// A text on the GPU.
struct TextPart {
  TextLayer layer;
  QSizeF canvas;
  double scale = 0;
  std::optional<double> zoom;  // if its scale is animated
  QRectF place;
  QPointF middle;
  std::unique_ptr<QRhiTexture> texture;  // null if there is nothing to see
};

/// One pixel, drawn over the whole canvas.
struct SolidPart {
  std::unique_ptr<QRhiTexture> texture;
};

/// One place of a frame at which an image is drawn: the same image can be there several times, at
/// other opacities.
struct ImageDraw {
  std::shared_ptr<void> owner;  // of the texture
  QRhiTexture* texture = nullptr;
  std::unique_ptr<QRhiBuffer> block;
  std::unique_ptr<QRhiShaderResourceBindings> bindings;
};

/// Whether both are the same image, at any place, opacity and scale.
bool same_text(const TextLayer& a, const TextLayer& b) {
  return a.text == b.text && a.word == b.word && a.motion.letters == b.motion.letters &&
         a.motion.words == b.motion.words && same_paint(a.style, b.style) &&
         area_needed(a) == area_needed(b);
}

}  // namespace

struct FrameDrawer::State {
  QRhi* rhi;
  CVMetalTextureCacheRef cache = nullptr;
  std::unique_ptr<QRhiSampler> sampler;
  std::unique_ptr<QRhiGraphicsPipeline> video_pipeline, image_pipeline;
  EffectChain effects;
  /// Draws a video into a work picture of `effects`.
  std::unique_ptr<QRhiGraphicsPipeline> work_pipeline;
  /// What the first two pipelines were made for.
  QVector<quint32> target_format;
  int samples = 0;

  std::vector<std::shared_ptr<VideoPart>> videos;
  int texts_painted = 0;
  std::list<std::shared_ptr<TextPart>> texts;        // most recently used first
  std::array<std::shared_ptr<SolidPart>, 2> solids;  // black, white
  std::vector<std::shared_ptr<ImageDraw>> images;    // in the order they are drawn
  /// Everything used by the last frames, until the GPU is certainly done with them.
  std::deque<std::vector<std::shared_ptr<void>>> in_use;

  struct Draw {
    QRhiGraphicsPipeline* pipeline;
    QRhiShaderResourceBindings* bindings;
  };
  std::vector<Draw> draws;
  QSize size;

  explicit State(QRhi* owner) : rhi(owner), effects(owner) {
    const auto* metal = static_cast<const QRhiMetalNativeHandles*>(rhi->nativeHandles());
    CVMetalTextureCacheCreate(nullptr, nullptr, (id<MTLDevice>)metal->dev, nullptr, &cache);
    sampler.reset(rhi->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::None,
                                  QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge));
    sampler->create();
  }
  State(const State&) = delete;
  State& operator=(const State&) = delete;
  ~State() {
    draws.clear();
    videos.clear();
    texts.clear();
    images.clear();
    solids = {};
    in_use.clear();
    if (cache) CFRelease(cache);
  }

  std::unique_ptr<QRhiBuffer> new_block(std::size_t bytes) const {
    std::unique_ptr<QRhiBuffer> block(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer,
                                                     static_cast<quint32>(bytes)));
    block->create();
    return block;
  }

  /// The picture on the GPU; the same as before if it was drawn in the last frame. Null if the GPU
  /// can't read it.
  std::shared_ptr<VideoPart> video_part(const Picture& picture,
                                        std::vector<std::shared_ptr<VideoPart>>& before) const {
    const auto same = std::ranges::find_if(
        before, [&](const auto& part) { return part && part->picture.pixels == picture.pixels; });
    if (same != before.end()) return std::exchange(*same, nullptr);

    CVPixelBufferRef buffer = picture.pixels.get();
    auto part = std::make_shared<VideoPart>();
    part->picture = picture;
    part->bits = is_10_bit(buffer) ? 10 : 8;
    for (std::size_t i = 0; i < 2; ++i) {
      const bool luma = i == 0;
      const std::size_t width = CVPixelBufferGetWidthOfPlane(buffer, i);
      const std::size_t height = CVPixelBufferGetHeightOfPlane(buffer, i);
      const MTLPixelFormat metal = part->bits > 8
                                       ? (luma ? MTLPixelFormatR16Unorm : MTLPixelFormatRG16Unorm)
                                       : (luma ? MTLPixelFormatR8Unorm : MTLPixelFormatRG8Unorm);
      const QRhiTexture::Format format = part->bits > 8
                                             ? (luma ? QRhiTexture::R16 : QRhiTexture::RG16)
                                             : (luma ? QRhiTexture::R8 : QRhiTexture::RG8);
      if (CVMetalTextureCacheCreateTextureFromImage(nullptr, cache, buffer, nullptr, metal, width,
                                                    height, i,
                                                    &part->planes[i]) != kCVReturnSuccess) {
        return nullptr;
      }
      part->textures[i].reset(
          rhi->newTexture(format, QSize(static_cast<int>(width), static_cast<int>(height))));
      // Qt takes a Metal texture as a number.
      const void* texture = (__bridge void*)CVMetalTextureGetTexture(part->planes[i]);
      part->textures[i]->createFrom({reinterpret_cast<quint64>(texture), 0});
    }
    part->block = new_block(sizeof(VideoBlock));
    part->bindings.reset(rhi->newShaderResourceBindings());
    part->bindings->setBindings(
        {Binding::uniformBuffer(0, kBothStages, part->block.get()),
         Binding::sampledTexture(1, Binding::FragmentStage, part->textures[0].get(), sampler.get()),
         Binding::sampledTexture(2, Binding::FragmentStage, part->textures[1].get(),
                                 sampler.get())});
    part->bindings->create();
    return part;
  }

  std::shared_ptr<TextPart> text_part(const TextLayer& layer, const PreviewFrame& frame,
                                      double scale, QRhiResourceUpdateBatch* updates) {
    const QSizeF canvas(frame.width, frame.height);
    const auto zoom = layer.scale ? std::optional(text_zoom(layer)) : std::nullopt;
    const auto same = std::ranges::find_if(texts, [&](const auto& part) {
      return part->scale == scale && part->zoom == zoom && part->canvas == canvas &&
             same_text(part->layer, layer);
    });
    if (same != texts.end()) {
      texts.splice(texts.begin(), texts, same);
      return texts.front();
    }
    ++texts_painted;
    TextImage painted = paint_text(layer, frame.width, frame.height, scale);
    auto part = std::make_shared<TextPart>();
    part->layer = layer;
    part->canvas = canvas;
    part->scale = scale;
    part->zoom = zoom;
    part->place = painted.place;
    part->middle = painted.middle;
    if (!painted.image.isNull()) {
      part->texture.reset(rhi->newTexture(QRhiTexture::RGBA8, painted.image.size()));
      part->texture->create();
      updates->uploadTexture(part->texture.get(), painted.image);
    }
    texts.push_front(part);
    return part;
  }

  std::shared_ptr<SolidPart> solid_part(bool white, QRhiResourceUpdateBatch* updates) {
    std::shared_ptr<SolidPart>& part = solids[white ? 1 : 0];
    if (part) return part;
    part = std::make_shared<SolidPart>();
    part->texture.reset(rhi->newTexture(QRhiTexture::RGBA8, QSize(1, 1)));
    part->texture->create();
    QImage pixel(1, 1, QImage::Format_RGBA8888_Premultiplied);
    pixel.fill(white ? Qt::white : Qt::black);
    updates->uploadTexture(part->texture.get(), pixel);
    return part;
  }

  /// The frame's image number `index`, with the texture of `part`.
  std::shared_ptr<ImageDraw> image_draw(std::size_t index, const auto& part) {
    if (index >= images.size()) images.resize(index + 1);
    std::shared_ptr<ImageDraw>& image = images[index];
    if (image && image->texture == part->texture.get()) return image;
    image = std::make_shared<ImageDraw>();
    image->owner = part;
    image->texture = part->texture.get();
    image->block = new_block(sizeof(ImageBlock));
    image->bindings.reset(rhi->newShaderResourceBindings());
    image->bindings->setBindings(
        {Binding::uniformBuffer(0, kBothStages, image->block.get()),
         Binding::sampledTexture(1, Binding::FragmentStage, image->texture, sampler.get())});
    image->bindings->create();
    return image;
  }

  /// Pipelines depend on the target's format, and on the shape of the bindings, which is always the
  /// same.
  std::unique_ptr<QRhiGraphicsPipeline> new_pipeline(const QString& shader,
                                                     QRhiShaderResourceBindings* bindings,
                                                     QRhiRenderPassDescriptor* pass,
                                                     int sample_count) const {
    std::unique_ptr<QRhiGraphicsPipeline> pipeline(rhi->newGraphicsPipeline());
    pipeline->setTopology(QRhiGraphicsPipeline::TriangleStrip);
    pipeline->setShaderStages(
        {{QRhiShaderStage::Vertex, load_shader(shader + QStringLiteral(".vert.qsb"))},
         {QRhiShaderStage::Fragment, load_shader(shader + QStringLiteral(".frag.qsb"))}});
    QRhiGraphicsPipeline::TargetBlend over;  // the defaults are for multiplied colours
    over.enable = true;
    pipeline->setTargetBlends({over});
    pipeline->setVertexInputLayout({});
    pipeline->setSampleCount(sample_count);
    pipeline->setShaderResourceBindings(bindings);
    pipeline->setRenderPassDescriptor(pass);
    pipeline->create();
    return pipeline;
  }

  /// The layer's picture with its effects, on a transparent canvas. `block` is that of the video
  /// shaders.
  std::shared_ptr<WorkPicture> with_effects(const LayerPicture& layer, const VideoPart& part,
                                            VideoBlock block, const PreviewFrame& frame,
                                            QRhiCommandBuffer* commands) {
    std::shared_ptr<WorkPicture> picture = effects.take();
    block.more[0] = 1;  // the result gets the opacity
    QRhiResourceUpdateBatch* updates = rhi->nextResourceUpdateBatch();
    updates->updateDynamicBuffer(part.block.get(), 0, sizeof block, &block);
    if (!work_pipeline) {
      work_pipeline = new_pipeline(QStringLiteral("video"), part.bindings.get(), effects.pass(), 1);
    }
    commands->beginPass(picture->target.get(), QColor(0, 0, 0, 0), {1.0F, 0}, updates);
    record(commands, {work_pipeline.get(), part.bindings.get()});
    commands->endPass();
    return effects.apply(std::move(picture), layer, frame, commands);
  }

  void record(QRhiCommandBuffer* commands, const Draw& part) const {
    commands->setGraphicsPipeline(part.pipeline);
    commands->setViewport(
        {0, 0, static_cast<float>(size.width()), static_cast<float>(size.height())});
    commands->setShaderResources(part.bindings);
    commands->draw(4);
  }
};

FrameDrawer::FrameDrawer(QRhi* rhi) : state_(std::make_unique<State>(rhi)) {}
FrameDrawer::~FrameDrawer() = default;

void FrameDrawer::prepare(const PreviewFrame& frame, QRhiRenderTarget* target,
                          QRhiResourceUpdateBatch* updates, QRhiCommandBuffer* commands) {
  State& s = *state_;
  s.draws.clear();
  s.size = target->pixelSize();
  s.effects.begin_frame(s.size);
  const QVector<quint32> format = target->renderPassDescriptor()->serializedFormat();
  if (format != s.target_format || target->sampleCount() != s.samples) {
    s.video_pipeline.reset();
    s.image_pipeline.reset();
    s.target_format = format;
    s.samples = target->sampleCount();
  }

  const std::array<float, 16> correction = values(s.rhi->clipSpaceCorrMatrix());
  const auto part_of_canvas = [&](double x, double y, double width, double height) {
    return std::array{static_cast<float>(x / frame.width), static_cast<float>(y / frame.height),
                      static_cast<float>(width / frame.width),
                      static_cast<float>(height / frame.height)};
  };
  std::vector<std::shared_ptr<VideoPart>> videos;
  std::vector<std::shared_ptr<void>> used;
  std::size_t images = 0;
  const auto draw_image = [&](const auto& part, const std::array<float, 4>& place, double opacity,
                              const Turn& turn = {}) {
    const auto image = s.image_draw(images++, part);
    const double angle = turn.degrees * std::numbers::pi / 180;
    // Without a turn all is multiplied by 1, so the place stays exact.
    const bool turned = turn.degrees != 0;
    const ImageBlock block{
        .correction = correction,
        .place = place,
        .more = floats(opacity, turned ? frame.width : 1, turned ? frame.height : 1, 0),
        .turn = turned ? floats(std::cos(angle), std::sin(angle), turn.middle.x() / frame.width,
                                turn.middle.y() / frame.height)
                       : floats(1, 0, 0, 0)};
    updates->updateDynamicBuffer(image->block.get(), 0, sizeof block, &block);
    if (!s.image_pipeline) {
      s.image_pipeline = s.new_pipeline(QStringLiteral("image"), image->bindings.get(),
                                        target->renderPassDescriptor(), target->sampleCount());
    }
    s.draws.push_back({s.image_pipeline.get(), image->bindings.get()});
    used.push_back(image);
  };
  for (const auto& layer : frame.layers) {
    if (const auto* shown = std::get_if<LayerPicture>(&layer)) {
      const auto part = s.video_part(shown->picture, s.videos);
      if (!part) continue;
      const Placement& at = shown->place;
      const double angle = at.rotation * std::numbers::pi / 180;
      const VideoBlock block{
          .correction = correction,
          .to_rgb = yuv_to_rgb(part->picture.colour, part->bits),
          .turn = values(turn_back(shown->rotation)),
          .place = floats(at.centre_x, at.centre_y, at.width, at.height),
          .source = floats(at.left, at.top, at.across, at.down),
          .canvas = floats(frame.width, frame.height, std::cos(angle), std::sin(angle)),
          .more = floats(at.opacity, at.rotation == 0 ? 0 : 1, 0, 0),
          .look = floats(shown->look.brightness, shown->look.contrast, shown->look.saturation,
                         shown->look.warmth),
          .options = {static_cast<int>(part->picture.colour.transfer), 0, 0, 0}};
      videos.push_back(part);
      used.push_back(part);
      if (!shown->effects.empty()) {
        draw_image(s.with_effects(*shown, *part, block, frame, commands), {0, 0, 1, 1}, at.opacity);
        continue;
      }
      updates->updateDynamicBuffer(part->block.get(), 0, sizeof block, &block);
      if (!s.video_pipeline) {
        s.video_pipeline = s.new_pipeline(QStringLiteral("video"), part->bindings.get(),
                                          target->renderPassDescriptor(), target->sampleCount());
      }
      s.draws.push_back({s.video_pipeline.get(), part->bindings.get()});
    } else if (const auto* solid = std::get_if<SolidLayer>(&layer)) {
      draw_image(s.solid_part(solid->white, updates), {0, 0, 1, 1}, solid->opacity);
    } else {
      const auto& text = std::get<TextLayer>(layer);
      const auto part =
          s.text_part(text, frame, static_cast<double>(s.size.width()) / frame.width, updates);
      if (!part->texture) continue;
      const double scale = text.scale.value_or(1) * text.motion.scale;
      const QPointF middle = part->middle + QPointF(0, text.motion.rise * frame.height);
      const QPointF corner = middle + (part->place.topLeft() - part->middle) * scale;
      const QSizeF size = part->place.size() * scale;
      draw_image(part, part_of_canvas(corner.x(), corner.y(), size.width(), size.height()),
                 text.opacity * text.motion.opacity,
                 {.degrees = static_cast<double>(rotation_degrees(text.style)), .middle = middle});
    }
  }
  s.images.resize(images);
  s.videos = std::move(videos);
  while (s.texts.size() > kSpareTexts) s.texts.pop_back();
  s.in_use.push_back(std::move(used));
  while (s.in_use.size() >
         static_cast<std::size_t>(s.rhi->resourceLimit(QRhi::FramesInFlight)) + 2) {
    s.in_use.pop_front();
  }
}

void FrameDrawer::draw(QRhiCommandBuffer* commands) {
  for (const State::Draw& part : state_->draws) state_->record(commands, part);
}

int FrameDrawer::texts_painted() const { return state_->texts_painted; }

}  // namespace editor
