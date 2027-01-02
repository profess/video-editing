// Pictures from FFmpeg in memory that the GPU and the Mac's encoders read.
#pragma once

#include <CoreVideo/CoreVideo.h>

#include <memory>
#include <type_traits>

struct AVFrame;
struct SwsContext;

namespace editor {

using PixelBuffer = std::shared_ptr<std::remove_pointer_t<CVPixelBufferRef>>;

/// Takes over a buffer that was just made or retained.
PixelBuffer keep_buffer(CVPixelBufferRef buffer);

/// Throws std::bad_alloc.
PixelBuffer make_buffer(int width, int height, OSType format);

/// Copies frames in ordinary memory to NV12, or P010 if they have more than 8 bits. Keeps the
/// range, limited or full. Not thread-safe.
class PixelCopier {
 public:
  PixelCopier();
  ~PixelCopier();
  PixelCopier(const PixelCopier&) = delete;
  PixelCopier& operator=(const PixelCopier&) = delete;

  /// Throws MediaError.
  PixelBuffer copy(const AVFrame& frame);

 private:
  struct Free {
    void operator()(SwsContext* scaler) const;
  };
  std::unique_ptr<SwsContext, Free> scaler_;
};

}  // namespace editor
