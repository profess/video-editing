#include "engine/drawing/frame_drawer.hpp"

#include <CoreVideo/CoreVideo.h>
#include <Metal/Metal.h>
#include <rhi/qrhi.h>

#include <QFile>
#include <QMatrix4x4>
#include <algorithm>
#include <array>
#include <deque>
#include <list>
#include <stdexcept>
#include <utility>
#include <vector>

#include "engine/drawing/colour.hpp"
#include "engine/drawing/text_painter.hpp"
#include "operations/support/params.hpp"

namespace editor {
namespace {

/// Layout of `Block` in video.vert and video.frag (std140).
struct VideoBlock {
  std::array<float, 16> correction;
  std::array<float, 16> to_rgb;
  std::array<float, 16> turn;
  std::array<float, 4> place;
  std::array<std::int32_t, 4> options;
};

/// Layout of `Block` in image.vert.
struct ImageBlock {
  std::array<float, 16> correction;
  std::array<float, 4> place;
};

/// Texts that are kept although they are not in the frame, for when they come back.
constexpr std::size_t kSpareTexts = 16;

QShader load_shader(const QString& name) {
  QFile file(QStringLiteral(":/engine/shaders/") + name);
  if (!file.open(QIODevice::ReadOnly)) throw std::runtime_error("a shader is missing");
  return QShader::fromSerialized(file.readAll());
}

std::array<float, 16> values(const QMatrix4x4& matrix) {
  std::array<float, 16> result{};
  std::copy_n(matrix.constData(), result.size(), result.begin());
  return result;
}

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
  std::string text;
  TextStyle style;
  QSizeF canvas;
  double scale = 0;
  QRectF place;
  std::unique_ptr<QRhiTexture> texture;  // null if there is nothing to see
  std::unique_ptr<QRhiBuffer> block;
  std::unique_ptr<QRhiShaderResourceBindings> bindings;
};

bool same_style(const TextStyle& a, const TextStyle& b) {
  return raw(a.font_size) == raw(b.font_size) && raw(a.color) == raw(b.color) &&
         a.position.value().value() == b.position.value().value() &&
         raw(a.background) == raw(b.background);
}

}  // namespace

struct FrameDrawer::State {
  QRhi* rhi;
  CVMetalTextureCacheRef cache = nullptr;
  std::unique_ptr<QRhiSampler> sampler;
  std::unique_ptr<QRhiGraphicsPipeline> video_pipeline, image_pipeline;
  /// What the pipelines were made for.
  QVector<quint32> target_format;
  int samples = 0;

  std::vector<std::shared_ptr<VideoPart>> videos;
  std::list<std::shared_ptr<TextPart>> texts;  // most recently used first
  /// Everything used by the last frames, until the GPU is certainly done with them.
  std::deque<std::vector<std::shared_ptr<void>>> in_use;

  struct Draw {
    QRhiGraphicsPipeline* pipeline;
    QRhiShaderResourceBindings* bindings;
  };
  std::vector<Draw> draws;
  QSize size;

  explicit State(QRhi* owner) : rhi(owner) {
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
    const auto same = std::ranges::find_if(texts, [&](const auto& part) {
      return part->text == layer.text && part->scale == scale && part->canvas == canvas &&
             same_style(part->style, layer.style);
    });
    if (same != texts.end()) {
      texts.splice(texts.begin(), texts, same);
      return texts.front();
    }
    TextImage painted = paint_text(layer, frame.width, frame.height, scale);
    auto part = std::make_shared<TextPart>();
    part->text = layer.text;
    part->style = layer.style;
    part->canvas = canvas;
    part->scale = scale;
    part->place = painted.place;
    if (!painted.image.isNull()) {
      part->texture.reset(rhi->newTexture(QRhiTexture::RGBA8, painted.image.size()));
      part->texture->create();
      updates->uploadTexture(part->texture.get(), painted.image);
      part->block = new_block(sizeof(ImageBlock));
      part->bindings.reset(rhi->newShaderResourceBindings());
      part->bindings->setBindings(
          {Binding::uniformBuffer(0, kBothStages, part->block.get()),
           Binding::sampledTexture(1, Binding::FragmentStage, part->texture.get(), sampler.get())});
      part->bindings->create();
    }
    texts.push_front(part);
    return part;
  }

  /// Pipelines depend on the target's format, and on the shape of the bindings, which is always the
  /// same.
  std::unique_ptr<QRhiGraphicsPipeline> new_pipeline(const QString& shader, bool blend,
                                                     QRhiShaderResourceBindings* bindings,
                                                     QRhiRenderTarget* target) const {
    std::unique_ptr<QRhiGraphicsPipeline> pipeline(rhi->newGraphicsPipeline());
    pipeline->setTopology(QRhiGraphicsPipeline::TriangleStrip);
    pipeline->setShaderStages(
        {{QRhiShaderStage::Vertex, load_shader(shader + QStringLiteral(".vert.qsb"))},
         {QRhiShaderStage::Fragment, load_shader(shader + QStringLiteral(".frag.qsb"))}});
    if (blend) {
      QRhiGraphicsPipeline::TargetBlend over;  // the defaults are for multiplied colours
      over.enable = true;
      pipeline->setTargetBlends({over});
    }
    pipeline->setVertexInputLayout({});
    pipeline->setSampleCount(target->sampleCount());
    pipeline->setShaderResourceBindings(bindings);
    pipeline->setRenderPassDescriptor(target->renderPassDescriptor());
    pipeline->create();
    return pipeline;
  }
};

FrameDrawer::FrameDrawer(QRhi* rhi) : state_(std::make_unique<State>(rhi)) {}
FrameDrawer::~FrameDrawer() = default;

void FrameDrawer::prepare(const PreviewFrame& frame, QRhiRenderTarget* target,
                          QRhiResourceUpdateBatch* updates) {
  State& s = *state_;
  s.draws.clear();
  s.size = target->pixelSize();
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
  for (const auto& layer : frame.layers) {
    if (const auto* shown = std::get_if<LayerPicture>(&layer)) {
      const auto part = s.video_part(shown->picture, s.videos);
      if (!part) continue;
      const Rect& rect = shown->rect;
      const VideoBlock block{.correction = correction,
                             .to_rgb = yuv_to_rgb(part->picture.colour, part->bits),
                             .turn = values(turn_back(shown->rotation)),
                             .place = part_of_canvas(rect.x, rect.y, rect.width, rect.height),
                             .options = {static_cast<int>(part->picture.colour.transfer), 0, 0, 0}};
      updates->updateDynamicBuffer(part->block.get(), 0, sizeof block, &block);
      if (!s.video_pipeline) {
        s.video_pipeline =
            s.new_pipeline(QStringLiteral("video"), false, part->bindings.get(), target);
      }
      s.draws.push_back({s.video_pipeline.get(), part->bindings.get()});
      videos.push_back(part);
      used.push_back(part);
    } else {
      const auto part = s.text_part(std::get<TextLayer>(layer), frame,
                                    static_cast<double>(s.size.width()) / frame.width, updates);
      if (!part->texture) continue;
      const QRectF& place = part->place;
      const ImageBlock block{
          .correction = correction,
          .place = part_of_canvas(place.x(), place.y(), place.width(), place.height())};
      updates->updateDynamicBuffer(part->block.get(), 0, sizeof block, &block);
      if (!s.image_pipeline) {
        s.image_pipeline =
            s.new_pipeline(QStringLiteral("image"), true, part->bindings.get(), target);
      }
      s.draws.push_back({s.image_pipeline.get(), part->bindings.get()});
      used.push_back(part);
    }
  }
  s.videos = std::move(videos);
  while (s.texts.size() > kSpareTexts) s.texts.pop_back();
  s.in_use.push_back(std::move(used));
  while (s.in_use.size() >
         static_cast<std::size_t>(s.rhi->resourceLimit(QRhi::FramesInFlight)) + 2) {
    s.in_use.pop_front();
  }
}

void FrameDrawer::draw(QRhiCommandBuffer* commands) {
  for (const State::Draw& part : state_->draws) {
    commands->setGraphicsPipeline(part.pipeline);
    commands->setViewport({0, 0, static_cast<float>(state_->size.width()),
                           static_cast<float>(state_->size.height())});
    commands->setShaderResources(part.bindings);
    commands->draw(4);
  }
}

}  // namespace editor
