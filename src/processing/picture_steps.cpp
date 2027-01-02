#include "processing/picture_steps.hpp"

#include <algorithm>

#include "media/media_file.hpp"

extern "C" {
#include <libavutil/frame.h>
#include <libavutil/hwcontext_videotoolbox.h>
}

namespace editor {

bool is_cut(const AVFrame& frame) { return frame_metadata(frame, "lavfi.scd.time") != nullptr; }

void tag_colours(const PixelBuffer& buffer, const PictureFormat& format) {
  CFStringRef matrix =
      av_map_videotoolbox_color_matrix_from_av(static_cast<AVColorSpace>(format.matrix));
  if (!matrix) {
    matrix = std::min(format.width, format.height) >= 720 ? kCVImageBufferYCbCrMatrix_ITU_R_709_2
                                                          : kCVImageBufferYCbCrMatrix_ITU_R_601_4;
  }
  CFStringRef primaries =
      av_map_videotoolbox_color_primaries_from_av(static_cast<AVColorPrimaries>(format.primaries));
  CFStringRef transfer = av_map_videotoolbox_color_trc_from_av(
      static_cast<AVColorTransferCharacteristic>(format.transfer));
  const auto set = [&](CFStringRef key, CFStringRef value) {
    CVBufferSetAttachment(buffer.get(), key, value, kCVAttachmentMode_ShouldPropagate);
  };
  set(kCVImageBufferYCbCrMatrixKey, matrix);
  set(kCVImageBufferColorPrimariesKey,
      primaries ? primaries : kCVImageBufferColorPrimaries_ITU_R_709_2);
  set(kCVImageBufferTransferFunctionKey,
      transfer ? transfer : kCVImageBufferTransferFunction_ITU_R_709_2);
}

}  // namespace editor
