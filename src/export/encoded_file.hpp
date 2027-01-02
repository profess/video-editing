// A media file that is being written, and the sound in it. Only for the writers in this folder.
#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

#include "media/libav.hpp"

namespace editor {

/// What a writer says if FFmpeg can't go on.
inline constexpr const char* kWriteFailed = "the file could not be written";

/// Throws MediaError. Add the streams, then `begin`.
class EncodedFile {
 public:
  /// `muxer` is FFmpeg's name of the kind of file.
  EncodedFile(const std::filesystem::path& path, const char* muxer);

  /// An open encoder is needed for a stream; this only finds it.
  static const AVCodec* encoder(const char* name);

  AVStream& add_stream(const AVCodecContext& codec);
  /// One without an encoder.
  AVStream& add_stream();
  /// Writes the header. `option` and `value` are for the muxer.
  void begin(const char* option, const char* value);
  /// Writes what the encoder makes of a frame. Null ends the stream.
  void encode(AVCodecContext& codec, const AVStream& stream, const AVFrame* frame);
  /// Times are in the stream's own unit.
  void write(AVPacket& packet);
  void finish();

 private:
  struct Close {
    void operator()(AVFormatContext* output) const {
      avio_closep(&output->pb);
      avformat_free_context(output);
    }
  };
  std::filesystem::path path_;
  std::unique_ptr<AVFormatContext, Close> output_;
  av::Packet packet_;
};

/// Stereo sound at 48 kHz in a file.
class SoundStream {
 public:
  enum class Format { aac, pcm };  // PCM has 24 bits

  /// Before the file's `begin`.
  SoundStream(EncodedFile& file, Format format);
  void add(const float* samples, std::int64_t frames);
  void finish();

 private:
  void encode_block(std::int64_t frames);

  EncodedFile& file_;
  av::Decoder codec_;  // FFmpeg has one type for both
  AVStream* stream_ = nullptr;
  av::Frame block_;
  std::int64_t written_ = 0;
  std::vector<float> waiting_;  // samples that don't fill a block yet
};

}  // namespace editor
