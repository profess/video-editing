#include "engine/drawing/frame_drawer.hpp"

#include <CoreVideo/CoreVideo.h>
#include <Metal/Metal.h>
#include <rhi/qrhi.h>

#include <QColor>
#include <QMatrix4x4>
#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <list>
#include <map>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

#include "document/shapes.hpp"
#include "document/text_style.hpp"
#include "engine/drawing/colour.hpp"
#include "engine/drawing/effect_chain.hpp"
#include "engine/drawing/gpu_values.hpp"
#include "engine/drawing/text_painter.hpp"

namespace editor {
namespace {

/// Layout of `Block` in video.vert, video.frag and still.frag (std140).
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

/// Layout of `Block` in shape.vert and shape.frag.
struct ShapeBlock {
  std::array<float, 16> correction;
  std::array<float, 4> canvas;
  std::array<float, 4> place;
  std::array<float, 4> colour;
  std::array<float, 4> second_colour;
  std::array<float, 4> outline_colour;
  std::array<float, 4> more;
  std::array<float, 4> directions;
  std::array<std::int32_t, 4> options;
  std::array<std::array<float, 4>, 10> corners;
};

/// Layout of `Block` in transition.vert and transition.frag.
struct TransitionBlock {
  std::array<float, 16> correction;
  std::array<float, 4> canvas;
  std::array<float, 4> along;
  std::array<float, 4> opacity;
  std::array<std::int32_t, 4> which;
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

/// Whether a value takes 16 bits: 10 of them or all are used, the highest first. ProRes and some
/// cameras have more colour than 4:2:0.
bool is_10_bit(CVPixelBufferRef buffer) {
  switch (CVPixelBufferGetPixelFormatType(buffer)) {
    case kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange:
    case kCVPixelFormatType_420YpCbCr10BiPlanarFullRange:
    case kCVPixelFormatType_422YpCbCr10BiPlanarVideoRange:
    case kCVPixelFormatType_422YpCbCr10BiPlanarFullRange:
    case kCVPixelFormatType_444YpCbCr10BiPlanarVideoRange:
    case kCVPixelFormatType_444YpCbCr10BiPlanarFullRange:
    case kCVPixelFormatType_422YpCbCr16BiPlanarVideoRange:
    case kCVPixelFormatType_444YpCbCr16BiPlanarVideoRange:
      return true;
    default:
      return false;
  }
}

/// `pixels`: drawn pixels per canvas pixel.
ShapeBlock shape_block(const ShapeLayer& layer, const PreviewFrame& frame,
                       const std::array<float, 16>& correction, double pixels) {
  const ShapeStyle& style = layer.style;
  const Placement& at = layer.place;
  const double angle = at.rotation * std::numbers::pi / 180;
  const double gradient = gradient_degrees(style) * std::numbers::pi / 180;
  const auto colour = [](const std::string& name, double opacity = 1) {
    const QColor value(QString::fromStdString(name));
    return floats(value.redF(), value.greenF(), value.blueF(), opacity);
  };
  const std::string reveal = reveal_of(style);
  const double reveal_x = reveal == "right" ? 1 : reveal == "left" ? -1 : 0;
  const double reveal_y = reveal == "down" ? 1 : reveal == "up" ? -1 : 0;
  const auto corners = shape_corners(layer.shape);
  ShapeBlock block{
      .correction = correction,
      .canvas = floats(frame.width, frame.height, std::cos(angle), std::sin(angle)),
      .place = floats(at.centre_x, at.centre_y, at.width / 2, at.height / 2),
      .colour = colour(color_of(style), at.opacity),
      .second_colour = colour(second_color(style).value_or("#000000")),
      .outline_colour = colour(outline_color(style)),
      .more = floats(corner_percent(style) / 100.0 * std::min(at.width, at.height),
                     outline_percent(style) / 100 * frame.height, pixels, layer.revealed),
      .directions = floats(std::cos(gradient), std::sin(gradient), reveal_x, reveal_y),
      .options = {layer.shape == "rectangle" ? 0
                  : layer.shape == "ellipse" ? 1
                                             : 2,
                  static_cast<std::int32_t>(corners.size()), is_filled(style) ? 1 : 0,
                  second_color(style) ? 1 : 0},
      .corners = {}};
  for (std::size_t i = 0; i < corners.size(); ++i) {
    block.corners[i] = floats(corners[i][0] * at.width / 2, corners[i][1] * at.height / 2, 0, 0);
  }
  return block;
}

bool is_still(const Picture& picture) {
  return CVPixelBufferGetPixelFormatType(picture.pixels.get()) == kCVPixelFormatType_32BGRA;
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

/// The picture of a still on the GPU, with smaller versions of it: one that is shown small would
/// flicker without them.
struct StillPart {
  std::shared_ptr<__CVBuffer> pixels;
  std::unique_ptr<QRhiTexture> texture;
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

/// One pixel, drawn over the whole canvas, or read instead of a picture that is missing.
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

/// One place of a frame at which a shape is drawn, which needs no texture.
struct ShapeDraw {
  std::unique_ptr<QRhiBuffer> block;
  std::unique_ptr<QRhiShaderResourceBindings> bindings;
};

/// One place of a frame at which a transition is drawn.
struct TransitionDraw {
  std::shared_ptr<void> before_owner, after_owner;
  QRhiTexture* before = nullptr;
  QRhiTexture* after = nullptr;
  std::unique_ptr<QRhiBuffer> block;
  std::unique_ptr<QRhiShaderResourceBindings> bindings;
};

/// Colours that are kept for the next dip.
constexpr std::size_t kMostSolids = 16;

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
  std::unique_ptr<QRhiSampler> sampler, still_sampler;
  std::unique_ptr<QRhiGraphicsPipeline> video_pipeline, still_pipeline, image_pipeline,
      shape_pipeline, transition_pipeline;
  EffectChain effects;
  /// Draw a video and a still into a work picture of `effects`.
  std::unique_ptr<QRhiGraphicsPipeline> work_pipeline, still_work_pipeline;
  /// What the first five pipelines were made for.
  QVector<quint32> target_format;
  int samples = 0;

  std::vector<std::shared_ptr<VideoPart>> videos;
  std::vector<std::shared_ptr<StillPart>> stills;       // of the last frame
  std::vector<std::shared_ptr<ImageDraw>> still_draws;  // in the order they are drawn
  int texts_painted = 0;
  std::list<std::shared_ptr<TextPart>> texts;                // most recently used first
  std::map<std::string, std::shared_ptr<SolidPart>> solids;  // by colour; "" is transparent
  std::vector<std::shared_ptr<ImageDraw>> images;            // in the order they are drawn
  std::vector<std::shared_ptr<ShapeDraw>> shapes;            // also
  std::vector<std::shared_ptr<TransitionDraw>> transitions;  // also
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
    still_sampler.reset(rhi->newSampler(QRhiSampler::Linear, QRhiSampler::Linear,
                                        QRhiSampler::Linear, QRhiSampler::ClampToEdge,
                                        QRhiSampler::ClampToEdge));
    still_sampler->create();
  }
  State(const State&) = delete;
  State& operator=(const State&) = delete;
  ~State() {
    draws.clear();
    videos.clear();
    still_draws.clear();
    stills.clear();
    texts.clear();
    images.clear();
    shapes.clear();
    transitions.clear();
    solids.clear();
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

  /// The still on the GPU; the same as before if it was in the last frame or is in this one
  /// already.
  std::shared_ptr<StillPart> still_part(const Picture& picture,
                                        std::vector<std::shared_ptr<StillPart>>& now,
                                        QRhiCommandBuffer* commands) const {
    const auto is_it = [&](const auto& part) { return part->pixels == picture.pixels; };
    if (const auto same = std::ranges::find_if(now, is_it); same != now.end()) return *same;
    if (const auto same = std::ranges::find_if(stills, is_it); same != stills.end()) {
      now.push_back(*same);
      return *same;
    }
    CVPixelBufferRef buffer = picture.pixels.get();
    const QSize size(static_cast<int>(CVPixelBufferGetWidth(buffer)),
                     static_cast<int>(CVPixelBufferGetHeight(buffer)));
    auto part = std::make_shared<StillPart>();
    part->pixels = picture.pixels;
    part->texture.reset(rhi->newTexture(
        QRhiTexture::BGRA8, size, 1, QRhiTexture::MipMapped | QRhiTexture::UsedWithGenerateMips));
    if (!part->texture->create()) return nullptr;
    CVPixelBufferLockBaseAddress(buffer, kCVPixelBufferLock_ReadOnly);
    const auto row = static_cast<qsizetype>(CVPixelBufferGetBytesPerRow(buffer));
    QRhiTextureSubresourceUploadDescription pixels(QByteArray::fromRawData(
        static_cast<const char*>(CVPixelBufferGetBaseAddress(buffer)), row * size.height()));
    pixels.setDataStride(static_cast<quint32>(row));
    // Now, and not with the main pass: effects are drawn before it.
    QRhiResourceUpdateBatch* updates = rhi->nextResourceUpdateBatch();
    updates->uploadTexture(part->texture.get(), QRhiTextureUploadEntry(0, 0, pixels));
    updates->generateMips(part->texture.get());
    commands->resourceUpdate(updates);
    CVPixelBufferUnlockBaseAddress(buffer, kCVPixelBufferLock_ReadOnly);
    now.push_back(part);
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

  /// `color` is "#RRGGBB", or empty for nothing at all.
  std::shared_ptr<SolidPart> solid_part(const std::string& color,
                                        QRhiResourceUpdateBatch* updates) {
    if (const auto same = solids.find(color); same != solids.end()) return same->second;
    if (solids.size() >= kMostSolids) solids.clear();
    auto part = std::make_shared<SolidPart>();
    part->texture.reset(rhi->newTexture(QRhiTexture::RGBA8, QSize(1, 1)));
    part->texture->create();
    QImage pixel(1, 1, QImage::Format_RGBA8888_Premultiplied);
    pixel.fill(color.empty() ? QColor(0, 0, 0, 0) : QColor(QString::fromStdString(color)));
    updates->uploadTexture(part->texture.get(), pixel);
    solids[color] = part;
    return part;
  }

  /// The frame's image number `index` of `all`, with the texture of `part`.
  std::shared_ptr<ImageDraw> image_draw(std::vector<std::shared_ptr<ImageDraw>>& all,
                                        std::size_t index, const auto& part,
                                        std::size_t block_bytes, QRhiSampler* with) const {
    if (index >= all.size()) all.resize(index + 1);
    std::shared_ptr<ImageDraw>& image = all[index];
    if (image && image->texture == part->texture.get()) return image;
    image = std::make_shared<ImageDraw>();
    image->owner = part;
    image->texture = part->texture.get();
    image->block = new_block(block_bytes);
    image->bindings.reset(rhi->newShaderResourceBindings());
    image->bindings->setBindings(
        {Binding::uniformBuffer(0, kBothStages, image->block.get()),
         Binding::sampledTexture(1, Binding::FragmentStage, image->texture, with)});
    image->bindings->create();
    return image;
  }

  /// The frame's shape number `index`.
  std::shared_ptr<ShapeDraw> shape_draw(std::size_t index) {
    if (index < shapes.size()) return shapes[index];
    auto shape = std::make_shared<ShapeDraw>();
    shape->block = new_block(sizeof(ShapeBlock));
    shape->bindings.reset(rhi->newShaderResourceBindings());
    shape->bindings->setBindings({Binding::uniformBuffer(0, kBothStages, shape->block.get())});
    shape->bindings->create();
    shapes.push_back(shape);
    return shape;
  }

  /// The frame's transition number `index`, between the textures of these two.
  std::shared_ptr<TransitionDraw> transition_draw(
      std::size_t index, const std::pair<std::shared_ptr<void>, QRhiTexture*>& before,
      const std::pair<std::shared_ptr<void>, QRhiTexture*>& after) {
    if (index >= transitions.size()) transitions.resize(index + 1);
    std::shared_ptr<TransitionDraw>& draw = transitions[index];
    if (draw && draw->before == before.second && draw->after == after.second) return draw;
    draw = std::make_shared<TransitionDraw>();
    draw->before_owner = before.first;
    draw->after_owner = after.first;
    draw->before = before.second;
    draw->after = after.second;
    draw->block = new_block(sizeof(TransitionBlock));
    draw->bindings.reset(rhi->newShaderResourceBindings());
    draw->bindings->setBindings(
        {Binding::uniformBuffer(0, kBothStages, draw->block.get()),
         Binding::sampledTexture(1, Binding::FragmentStage, draw->before, sampler.get()),
         Binding::sampledTexture(2, Binding::FragmentStage, draw->after, sampler.get())});
    draw->bindings->create();
    return draw;
  }

  /// Pipelines depend on the target's format, and on the shape of the bindings, which is always the
  /// same.
  std::unique_ptr<QRhiGraphicsPipeline> new_pipeline(const QString& vertex, const QString& fragment,
                                                     QRhiShaderResourceBindings* bindings,
                                                     QRhiRenderPassDescriptor* pass,
                                                     int sample_count) const {
    std::unique_ptr<QRhiGraphicsPipeline> pipeline(rhi->newGraphicsPipeline());
    pipeline->setTopology(QRhiGraphicsPipeline::TriangleStrip);
    pipeline->setShaderStages(
        {{QRhiShaderStage::Vertex, load_shader(vertex + QStringLiteral(".vert.qsb"))},
         {QRhiShaderStage::Fragment, load_shader(fragment + QStringLiteral(".frag.qsb"))}});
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

  /// The layer's picture with its mask and effects, on a transparent canvas. `part` is a VideoPart
  /// or the ImageDraw of a still, and `pipeline` the one of these two that draws it into a work
  /// picture.
  std::shared_ptr<WorkPicture> with_effects(const LayerPicture& layer, const auto& part,
                                            std::unique_ptr<QRhiGraphicsPipeline>& pipeline,
                                            const QString& fragment, VideoBlock block,
                                            const PreviewFrame& frame, QRhiCommandBuffer* commands,
                                            const PersonTexture& person) {
    std::shared_ptr<WorkPicture> picture = effects.take();
    block.more[0] = 1;  // the result gets the opacity
    QRhiResourceUpdateBatch* updates = rhi->nextResourceUpdateBatch();
    updates->updateDynamicBuffer(part.block.get(), 0, sizeof block, &block);
    if (!pipeline) {
      pipeline =
          new_pipeline(QStringLiteral("video"), fragment, part.bindings.get(), effects.pass(), 1);
    }
    commands->beginPass(picture->target.get(), QColor(0, 0, 0, 0), {1.0F, 0}, updates);
    record(commands, {pipeline.get(), part.bindings.get()});
    commands->endPass();
    return effects.apply(std::move(picture), layer, frame, commands, person);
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
    s.still_pipeline.reset();
    s.image_pipeline.reset();
    s.shape_pipeline.reset();
    s.transition_pipeline.reset();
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
  std::vector<std::shared_ptr<StillPart>> stills;
  std::size_t images = 0;
  std::size_t still_draws = 0;
  std::size_t shapes = 0;
  std::size_t transitions = 0;
  const double pixels = static_cast<double>(s.size.width()) / frame.width;
  const auto draw_image = [&](const auto& part, const std::array<float, 4>& place, double opacity,
                              const Turn& turn = {}) {
    const auto image = s.image_draw(s.images, images++, part, sizeof(ImageBlock), s.sampler.get());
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
      s.image_pipeline =
          s.new_pipeline(QStringLiteral("image"), QStringLiteral("image"), image->bindings.get(),
                         target->renderPassDescriptor(), target->sampleCount());
    }
    s.draws.push_back({s.image_pipeline.get(), image->bindings.get()});
    used.push_back(image);
  };
  // Takes a clip's picture to the GPU and calls `draw_picture` with it: a VideoPart or the
  // ImageDraw of a still, its fragment shader, the pipelines for the target and for a work picture,
  // and its block. Nothing happens if the GPU can't read it.
  const auto with_picture = [&](const LayerPicture& shown, const auto& draw_picture) {
    const Placement& at = shown.place;
    const double angle = at.rotation * std::numbers::pi / 180;
    VideoBlock block{.correction = correction,
                     .to_rgb = {},
                     .turn = values(turn_back(shown.rotation)),
                     .place = floats(at.centre_x, at.centre_y, at.width, at.height),
                     .source = floats(at.left, at.top, at.across, at.down),
                     .canvas = floats(frame.width, frame.height, std::cos(angle), std::sin(angle)),
                     .more = floats(at.opacity, at.rotation == 0 ? 0 : 1, 0, 0),
                     .look = floats(shown.look.brightness, shown.look.contrast,
                                    shown.look.saturation, shown.look.warmth),
                     .options = {}};
    if (is_still(shown.picture)) {
      const auto still = s.still_part(shown.picture, stills, commands);
      if (!still) return;
      const auto part = s.image_draw(s.still_draws, still_draws++, still, sizeof(VideoBlock),
                                     s.still_sampler.get());
      used.push_back(part);
      draw_picture(part, QStringLiteral("still"), s.still_pipeline, s.still_work_pipeline, block);
      return;
    }
    const auto part = s.video_part(shown.picture, s.videos);
    if (!part) return;
    block.to_rgb = yuv_to_rgb(part->picture.colour, part->bits);
    block.options = {static_cast<int>(part->picture.colour.transfer), 0, 0, 0};
    videos.push_back(part);
    used.push_back(part);
    draw_picture(part, QStringLiteral("video"), s.video_pipeline, s.work_pipeline, block);
  };
  // The outline of the persons in a clip, if one of its masks needs it.
  const auto person_of = [&](const LayerPicture& shown) -> PersonTexture {
    const auto outline = shown.person ? s.video_part(*shown.person, s.videos) : nullptr;
    if (!outline) return {};
    videos.push_back(outline);
    used.push_back(outline);
    return {outline, outline->textures[0].get()};
  };
  // One side of a transition, with its effects and without its opacity.
  const auto side = [&](const std::optional<LayerPicture>& shown) {
    std::pair<std::shared_ptr<void>, QRhiTexture*> result;
    if (shown) {
      with_picture(*shown, [&](const auto& part, const QString& fragment, auto&,
                               auto& work_pipeline, const VideoBlock& block) {
        const auto picture = s.with_effects(*shown, *part, work_pipeline, fragment, block, frame,
                                            commands, person_of(*shown));
        result = {picture, picture->texture.get()};
      });
    }
    if (!result.second) {
      const auto nothing = s.solid_part("", updates);
      result = {nothing, nothing->texture.get()};
    }
    return result;
  };
  for (const auto& layer : frame.layers) {
    if (const auto* shown = std::get_if<LayerPicture>(&layer)) {
      with_picture(*shown, [&](const auto& part, const QString& fragment, auto& pipeline,
                               auto& work_pipeline, const VideoBlock& block) {
        if (!shown->effects.empty() || shown->mask) {
          draw_image(s.with_effects(*shown, *part, work_pipeline, fragment, block, frame, commands,
                                    person_of(*shown)),
                     {0, 0, 1, 1}, shown->place.opacity);
          return;
        }
        updates->updateDynamicBuffer(part->block.get(), 0, sizeof block, &block);
        if (!pipeline) {
          pipeline = s.new_pipeline(QStringLiteral("video"), fragment, part->bindings.get(),
                                    target->renderPassDescriptor(), target->sampleCount());
        }
        s.draws.push_back({pipeline.get(), part->bindings.get()});
      });
    } else if (const auto* transition = std::get_if<TransitionPicture>(&layer)) {
      const auto before = side(transition->before);
      const auto after = side(transition->after);
      const auto draw = s.transition_draw(transitions++, before, after);
      const double angle = transition->angle * std::numbers::pi / 180;
      const auto opacity = [](const std::optional<LayerPicture>& picture) {
        return picture ? picture->place.opacity : 0;
      };
      const TransitionBlock block{
          .correction = correction,
          .canvas = floats(frame.width, frame.height, transition->progress, 0),
          .along = floats(std::cos(angle), std::sin(angle), 0, 0),
          .opacity = floats(opacity(transition->before), opacity(transition->after), 0, 0),
          .which = {transition->code, 0, 0, 0}};
      updates->updateDynamicBuffer(draw->block.get(), 0, sizeof block, &block);
      if (!s.transition_pipeline) {
        s.transition_pipeline = s.new_pipeline(
            QStringLiteral("transition"), QStringLiteral("transition"), draw->bindings.get(),
            target->renderPassDescriptor(), target->sampleCount());
      }
      s.draws.push_back({s.transition_pipeline.get(), draw->bindings.get()});
      used.push_back(draw);
    } else if (const auto* solid = std::get_if<SolidLayer>(&layer)) {
      draw_image(s.solid_part(solid->color, updates), {0, 0, 1, 1}, solid->opacity);
    } else if (const auto* shape = std::get_if<ShapeLayer>(&layer)) {
      const auto part = s.shape_draw(shapes++);
      const ShapeBlock block = shape_block(*shape, frame, correction, pixels);
      updates->updateDynamicBuffer(part->block.get(), 0, sizeof block, &block);
      if (!s.shape_pipeline) {
        s.shape_pipeline =
            s.new_pipeline(QStringLiteral("shape"), QStringLiteral("shape"), part->bindings.get(),
                           target->renderPassDescriptor(), target->sampleCount());
      }
      s.draws.push_back({s.shape_pipeline.get(), part->bindings.get()});
      used.push_back(part);
    } else {
      const auto& text = std::get<TextLayer>(layer);
      const auto part = s.text_part(text, frame, pixels, updates);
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
  s.shapes.resize(shapes);
  s.transitions.resize(transitions);
  s.videos = std::move(videos);
  s.still_draws.resize(still_draws);
  s.stills = std::move(stills);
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
