#include "media/pixel_buffer.hpp"

#include <array>
#include <cstdint>
#include <new>

#include "media/media_file.hpp"

extern "C" {
#include <libavutil/frame.h>
#include <libavutil/pixdesc.h>
#include <libswscale/swscale.h>
}

namespace editor {

PixelBuffer keep_buffer(CVPixelBufferRef buffer) { return {buffer, CVPixelBufferRelease}; }

PixelBuffer make_buffer(int width, int height, OSType format) {
  CFDictionaryRef empty =
      CFDictionaryCreate(nullptr, nullptr, nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                         &kCFTypeDictionaryValueCallBacks);
  const void* keys[] = {kCVPixelBufferIOSurfacePropertiesKey, kCVPixelBufferMetalCompatibilityKey};
  const void* values[] = {empty, kCFBooleanTrue};
  CFDictionaryRef options = CFDictionaryCreate(
      nullptr, keys, values, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
  CVPixelBufferRef buffer = nullptr;
  const CVReturn made =
      CVPixelBufferCreate(nullptr, static_cast<std::size_t>(width),
                          static_cast<std::size_t>(height), format, options, &buffer);
  CFRelease(options);
  CFRelease(empty);
  if (made != kCVReturnSuccess) throw std::bad_alloc();
  return keep_buffer(buffer);
}

void PixelCopier::Free::operator()(SwsContext* scaler) const { sws_freeContext(scaler); }

PixelCopier::PixelCopier() = default;
PixelCopier::~PixelCopier() = default;

PixelBuffer PixelCopier::copy(const AVFrame& frame) {
  const auto source = static_cast<AVPixelFormat>(frame.format);
  const bool deep = av_pix_fmt_desc_get(source)->comp[0].depth > 8;
  const bool full = frame.color_range == AVCOL_RANGE_JPEG;
  PixelBuffer result = make_buffer(frame.width, frame.height,
                                   deep ? (full ? kCVPixelFormatType_420YpCbCr10BiPlanarFullRange
                                                : kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange)
                                        : (full ? kCVPixelFormatType_420YpCbCr8BiPlanarFullRange
                                                : kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange));
  scaler_.reset(sws_getCachedContext(
      scaler_.release(), frame.width, frame.height, source, frame.width, frame.height,
      deep ? AV_PIX_FMT_P010 : AV_PIX_FMT_NV12, SWS_BILINEAR, nullptr, nullptr, nullptr));
  if (!scaler_) throw MediaError("the file's format is not supported");
  const int* matrix = sws_getCoefficients(SWS_CS_DEFAULT);
  sws_setColorspaceDetails(scaler_.get(), matrix, full, matrix, full, 0, 1 << 16, 1 << 16);
  CVPixelBufferRef buffer = result.get();
  CVPixelBufferLockBaseAddress(buffer, 0);
  std::array<std::uint8_t*, 4> planes{};
  std::array<int, 4> strides{};
  for (std::size_t i = 0; i < 2; ++i) {
    planes[i] = static_cast<std::uint8_t*>(CVPixelBufferGetBaseAddressOfPlane(buffer, i));
    strides[i] = static_cast<int>(CVPixelBufferGetBytesPerRowOfPlane(buffer, i));
  }
  sws_scale(scaler_.get(), frame.data, frame.linesize, 0, frame.height, planes.data(),
            strides.data());
  CVPixelBufferUnlockBaseAddress(buffer, 0);
  return result;
}

}  // namespace editor
