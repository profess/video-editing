#include "media/libav.hpp"

#include <array>
#include <cmath>
#include <string>

#include "media/media_file.hpp"

extern "C" {
#include <libavutil/display.h>
}

namespace editor::av {

int check(int result, const char* what) {
  if (result >= 0) return result;
  std::array<char, AV_ERROR_MAX_STRING_SIZE> text{};
  av_strerror(result, text.data(), text.size());
  throw MediaError(std::string(what) + ": " + text.data());
}

Input open(const std::filesystem::path& path) {
  AVFormatContext* opened = nullptr;
  check(avformat_open_input(&opened, path.c_str(), nullptr, nullptr), "cannot open the file");
  Input input(opened);
  check(avformat_find_stream_info(opened, nullptr), "cannot read the file");
  return input;
}

AVStream* video_stream(const AVFormatContext& input) {
  for (unsigned i = 0; i < input.nb_streams; ++i) {
    AVStream* stream = input.streams[i];
    const bool cover = (stream->disposition & AV_DISPOSITION_ATTACHED_PIC) != 0;
    if (stream->codecpar->codec_type == AVMEDIA_TYPE_VIDEO && !cover) return stream;
  }
  return nullptr;
}

AVStream* audio_stream(AVFormatContext& input) {
  const int index = av_find_best_stream(&input, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
  return index < 0 ? nullptr : input.streams[index];
}

int rotation(const AVStream& stream) {
  const AVCodecParameters& codec = *stream.codecpar;
  const AVPacketSideData* matrix = av_packet_side_data_get(
      codec.coded_side_data, codec.nb_coded_side_data, AV_PKT_DATA_DISPLAYMATRIX);
  if (!matrix) return 0;
  const double angle = av_display_rotation_get(reinterpret_cast<const std::int32_t*>(matrix->data));
  if (std::isnan(angle)) return 0;
  const int quarter_turns = static_cast<int>(std::lround(-angle / 90));
  return ((quarter_turns % 4 + 4) % 4) * 90;
}

std::int64_t origin(const AVFormatContext& input) {
  return input.start_time == AV_NOPTS_VALUE ? 0 : input.start_time;
}

}  // namespace editor::av
