#include "engine/video_item.hpp"

#include <CoreVideo/CoreVideo.h>
#include <Metal/Metal.h>
#include <rhi/qrhi.h>

#include <QFile>
#include <QMatrix4x4>
#include <QQuickWindow>
#include <array>
#include <deque>
#include <stdexcept>
#include <utility>

#include "engine/colour.hpp"

namespace editor {
namespace {

/// Layout of `Block` in the shaders (std140).
struct Block {
  std::array<float, 16> correction;
  std::array<float, 16> to_rgb;
  std::array<float, 16> turn;
  std::array<std::int32_t, 4> options;
};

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

/// The number in the strip of blocks at the top (see make_playback_clips.sh), or -1.
int read_number(const QByteArray& row, int width) {
  const auto bright = [&](int block) {
    const int x = (2 * block + 1) * width / 32;
    return static_cast<unsigned char>(row[static_cast<qsizetype>(x) * 4 + 1]) > 128;
  };
  if (!bright(0) || bright(1)) return -1;
  int number = 0;
  for (int bit = 0; bit < 14; ++bit) number |= static_cast<int>(bright(bit + 2)) << bit;
  return number;
}

}  // namespace

class VideoRenderer : public QQuickRhiItemRenderer {
 public:
  ~VideoRenderer() override {
    shown_.clear();
    if (cache_) CFRelease(cache_);
  }

 protected:
  void initialize(QRhiCommandBuffer* /*commands*/) override {
    if (!cache_) {
      const auto* metal = static_cast<const QRhiMetalNativeHandles*>(rhi()->nativeHandles());
      CVMetalTextureCacheCreate(nullptr, nullptr, (id<MTLDevice>)metal->dev, nullptr, &cache_);
      block_.reset(rhi()->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(Block)));
      block_->create();
      sampler_.reset(rhi()->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::None,
                                       QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge));
      sampler_->create();
    }
    pipeline_.reset();  // it belongs to the render target, which may be new
  }

  void synchronize(QQuickRhiItem* item) override {
    auto* video = static_cast<VideoItem*>(item);
    log_ = video->log_;
    if (video->player_ != player_) {
      player_ = video->player_;
      picture_ = {};
    }
    playing_ = player_ && player_->playing();
    if (!player_) return;
    turn_ = player_->video().rotation();
    VideoSource::Shown shown = player_->current();
    if (shown.picture && shown.picture->pixels != picture_.pixels) {
      picture_ = std::move(*shown.picture);
      is_new_ = true;
    }
  }

  void render(QRhiCommandBuffer* commands) override {
    QRhiResourceUpdateBatch* updates = rhi()->nextResourceUpdateBatch();
    const bool visible = picture_.pixels && (!is_new_ || import(picture_));
    if (visible) {
      if (!pipeline_) make_pipeline();
      const Block block{.correction = values(rhi()->clipSpaceCorrMatrix()),
                        .to_rgb = yuv_to_rgb(picture_.colour, bits_),
                        .turn = values(turn_back(turn_)),
                        .options = {static_cast<int>(picture_.colour.transfer), 0, 0, 0}};
      updates->updateDynamicBuffer(block_.get(), 0, sizeof block, &block);
    }
    commands->beginPass(renderTarget(), Qt::black, {1.0F, 0}, updates);
    if (visible) {
      const QSize size = renderTarget()->pixelSize();
      commands->setGraphicsPipeline(pipeline_.get());
      commands->setViewport(
          QRhiViewport(0, 0, static_cast<float>(size.width()), static_cast<float>(size.height())));
      commands->setShaderResources(shown_.back().bindings.get());
      commands->draw(4);
    }
    commands->endPass(visible && is_new_ && log_ ? read_marks() : nullptr);
    is_new_ = false;
    if (playing_) update();
  }

 private:
  /// A picture on the GPU. The last few are kept until the GPU is certainly done with them.
  struct OnGpu {
    Picture picture;
    std::array<CVMetalTextureRef, 2> planes{};
    std::array<std::unique_ptr<QRhiTexture>, 2> textures;
    std::unique_ptr<QRhiShaderResourceBindings> bindings;

    OnGpu() = default;
    OnGpu(const OnGpu&) = delete;
    OnGpu& operator=(const OnGpu&) = delete;
    ~OnGpu() {
      bindings.reset();
      for (auto& texture : textures) texture.reset();
      for (CVMetalTextureRef plane : planes) {
        if (plane) CFRelease(plane);
      }
    }
  };

  /// Makes the picture's memory visible to the GPU, without a copy.
  bool import(const Picture& picture) {
    CVPixelBufferRef buffer = picture.pixels.get();
    const OSType type = CVPixelBufferGetPixelFormatType(buffer);
    bits_ = type == kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange ||
                    type == kCVPixelFormatType_420YpCbCr10BiPlanarFullRange
                ? 10
                : 8;
    OnGpu& gpu = shown_.emplace_back();
    gpu.picture = picture;
    for (std::size_t i = 0; i < 2; ++i) {
      const bool luma = i == 0;
      const std::size_t width = CVPixelBufferGetWidthOfPlane(buffer, i);
      const std::size_t height = CVPixelBufferGetHeightOfPlane(buffer, i);
      const MTLPixelFormat metal = bits_ > 8
                                       ? (luma ? MTLPixelFormatR16Unorm : MTLPixelFormatRG16Unorm)
                                       : (luma ? MTLPixelFormatR8Unorm : MTLPixelFormatRG8Unorm);
      const QRhiTexture::Format format = bits_ > 8 ? (luma ? QRhiTexture::R16 : QRhiTexture::RG16)
                                                   : (luma ? QRhiTexture::R8 : QRhiTexture::RG8);
      if (CVMetalTextureCacheCreateTextureFromImage(nullptr, cache_, buffer, nullptr, metal, width,
                                                    height, i,
                                                    &gpu.planes[i]) != kCVReturnSuccess) {
        shown_.pop_back();
        return false;
      }
      gpu.textures[i].reset(
          rhi()->newTexture(format, QSize(static_cast<int>(width), static_cast<int>(height))));
      // Qt takes a Metal texture as a number.
      const void* texture = (__bridge void*)CVMetalTextureGetTexture(gpu.planes[i]);
      gpu.textures[i]->createFrom({reinterpret_cast<quint64>(texture), 0});
    }
    using Binding = QRhiShaderResourceBinding;
    gpu.bindings.reset(rhi()->newShaderResourceBindings());
    gpu.bindings->setBindings(
        {Binding::uniformBuffer(0, Binding::VertexStage | Binding::FragmentStage, block_.get()),
         Binding::sampledTexture(1, Binding::FragmentStage, gpu.textures[0].get(), sampler_.get()),
         Binding::sampledTexture(2, Binding::FragmentStage, gpu.textures[1].get(),
                                 sampler_.get())});
    gpu.bindings->create();
    while (shown_.size() >
           static_cast<std::size_t>(rhi()->resourceLimit(QRhi::FramesInFlight)) + 2) {
      shown_.pop_front();
    }
    return true;
  }

  void make_pipeline() {
    pipeline_.reset(rhi()->newGraphicsPipeline());
    pipeline_->setTopology(QRhiGraphicsPipeline::TriangleStrip);
    pipeline_->setShaderStages(
        {{QRhiShaderStage::Vertex, load_shader(QStringLiteral("video.vert.qsb"))},
         {QRhiShaderStage::Fragment, load_shader(QStringLiteral("video.frag.qsb"))}});
    pipeline_->setVertexInputLayout({});
    pipeline_->setSampleCount(renderTarget()->sampleCount());
    pipeline_->setShaderResourceBindings(shown_.back().bindings.get());
    pipeline_->setRenderPassDescriptor(renderTarget()->renderPassDescriptor());
    pipeline_->create();
  }

  /// Reads the number strip and the middle of the picture back from what was really drawn.
  QRhiResourceUpdateBatch* read_marks() {
    const QSize size = renderTarget()->pixelSize();
    const std::size_t index = log_->add(picture_.us);
    struct Marks {
      QRhiReadbackResult strip, middle;
      int arrived = 0;
    };
    auto marks = std::make_shared<Marks>();
    const auto arrived = [weak = std::weak_ptr(marks), log = log_, round = log_->round(), index,
                          width = size.width()] {
      const auto done = weak.lock();
      if (!done || ++done->arrived < 2) return;
      const auto bright = [&](int part) {
        return static_cast<unsigned char>(done->middle.data[part]) > 200;
      };
      log->set_marks(round, index, read_number(done->strip.data, width),
                     bright(0) && bright(1) && bright(2));
    };
    marks->strip.completed = arrived;
    marks->middle.completed = arrived;
    reads_.push_back(marks);
    if (reads_.size() > 8) reads_.pop_front();

    QRhiResourceUpdateBatch* updates = rhi()->nextResourceUpdateBatch();
    QRhiReadbackDescription strip(colorTexture());
    strip.setRect(QRect(0, size.height() / 24, size.width(), 1));
    updates->readBackTexture(strip, &marks->strip);
    QRhiReadbackDescription middle(colorTexture());
    middle.setRect(QRect(size.width() / 2, size.height() / 2, 1, 1));
    updates->readBackTexture(middle, &marks->middle);
    return updates;
  }

  std::shared_ptr<Player> player_;
  std::shared_ptr<DrawnLog> log_;
  Picture picture_;
  bool is_new_ = false;
  bool playing_ = false;
  int turn_ = 0;
  int bits_ = 8;

  CVMetalTextureCacheRef cache_ = nullptr;
  std::unique_ptr<QRhiBuffer> block_;
  std::unique_ptr<QRhiSampler> sampler_;
  std::deque<OnGpu> shown_;
  std::unique_ptr<QRhiGraphicsPipeline> pipeline_;
  std::deque<std::shared_ptr<void>> reads_;
};

std::size_t DrawnLog::add(std::int64_t us) {
  const std::scoped_lock lock(mutex_);
  entries_.push_back({.us = us});
  return entries_.size() - 1;
}

void DrawnLog::set_marks(std::size_t round, std::size_t index, int number, bool flash) {
  const std::scoped_lock lock(mutex_);
  if (round != round_) return;
  entries_[index].number = number;
  entries_[index].flash = flash;
}

void DrawnLog::presented() {
  const double now = SoundOutput::now();
  const std::scoped_lock lock(mutex_);
  for (auto entry = entries_.rbegin(); entry != entries_.rend() && entry->at == 0; ++entry) {
    entry->at = now;
  }
}

void DrawnLog::clear() {
  const std::scoped_lock lock(mutex_);
  entries_.clear();
  ++round_;
}

std::vector<Drawn> DrawnLog::entries() const {
  const std::scoped_lock lock(mutex_);
  return entries_;
}

std::size_t DrawnLog::round() const {
  const std::scoped_lock lock(mutex_);
  return round_;
}

VideoItem::VideoItem(QQuickItem* parent) : QQuickRhiItem(parent) {}

void VideoItem::set_player(std::shared_ptr<Player> player) {
  player_ = std::move(player);
  update();
}

void VideoItem::set_log(std::shared_ptr<DrawnLog> log) {
  log_ = std::move(log);
  if (log_) {
    connect(
        window(), &QQuickWindow::frameSwapped, this, [log = log_] { log->presented(); },
        Qt::DirectConnection);
  }
}

QQuickRhiItemRenderer* VideoItem::createRenderer() { return new VideoRenderer; }

}  // namespace editor
