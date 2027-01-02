#include "export/encoded_file.hpp"

#include <algorithm>
#include <cmath>

#include "media/media_file.hpp"
#include "playback/audio_plan.hpp"

extern "C" {
#include <libavutil/channel_layout.h>
}

namespace editor {

using namespace av;

namespace {

constexpr std::int64_t kBitRate = 192'000;

template <class Sample>
void convert(const std::vector<float>& from, std::int64_t count, double largest, std::uint8_t* to) {
  std::transform(from.begin(), from.begin() + count, reinterpret_cast<Sample*>(to),
                 [&](float sample) {
                   return static_cast<Sample>(
                       std::llround(std::clamp(static_cast<double>(sample), -1.0, 1.0) * largest));
                 });
}

}  // namespace

EncodedFile::EncodedFile(const std::filesystem::path& path, const char* muxer) : path_(path) {
  AVFormatContext* output = nullptr;
  check(avformat_alloc_output_context2(&output, nullptr, muxer, path.c_str()), kWriteFailed);
  output_.reset(output);
  packet_.reset(allocated(av_packet_alloc()));
}

const AVCodec* EncodedFile::encoder(const char* name) {
  const AVCodec* codec = avcodec_find_encoder_by_name(name);
  if (!codec) throw MediaError("this build can't write such files");
  return codec;
}

AVStream& EncodedFile::add_stream(const AVCodecContext& codec) {
  AVStream& stream = add_stream();
  check(avcodec_parameters_from_context(stream.codecpar, &codec), kWriteFailed);
  stream.time_base = codec.time_base;
  stream.avg_frame_rate = codec.framerate;
  return stream;
}

AVStream& EncodedFile::add_stream() {
  return *allocated(avformat_new_stream(output_.get(), nullptr));
}

void EncodedFile::begin(const char* option, const char* value) {
  check(avio_open(&output_->pb, path_.c_str(), AVIO_FLAG_WRITE), kWriteFailed);
  AVDictionary* options = nullptr;
  av_dict_set(&options, option, value, 0);
  const int result = avformat_write_header(output_.get(), &options);
  av_dict_free(&options);
  check(result, kWriteFailed);
}

void EncodedFile::encode(AVCodecContext& codec, const AVStream& stream, const AVFrame* frame) {
  check(avcodec_send_frame(&codec, frame), kWriteFailed);
  while (true) {
    const int result = avcodec_receive_packet(&codec, packet_.get());
    if (result == AVERROR(EAGAIN) || result == AVERROR_EOF) return;
    check(result, kWriteFailed);
    packet_->stream_index = stream.index;
    av_packet_rescale_ts(packet_.get(), codec.time_base, stream.time_base);
    write(*packet_);
  }
}

void EncodedFile::write(AVPacket& packet) {
  check(av_interleaved_write_frame(output_.get(), &packet), kWriteFailed);
}

void EncodedFile::finish() {
  check(av_write_trailer(output_.get()), kWriteFailed);
  check(avio_closep(&output_->pb), kWriteFailed);  // tells whether everything reached the disk
}

SoundStream::SoundStream(EncodedFile& file, Format format) : file_(file) {
  const AVCodec* codec = EncodedFile::encoder(format == Format::aac ? "aac_at" : "pcm_s24le");
  codec_.reset(allocated(avcodec_alloc_context3(codec)));
  // macOS's AAC encoder takes only 16 bits; PCM with 24 bits is given as 32.
  codec_->sample_fmt = format == Format::aac ? AV_SAMPLE_FMT_S16 : AV_SAMPLE_FMT_S32;
  codec_->sample_rate = kSampleRate;
  codec_->ch_layout = AV_CHANNEL_LAYOUT_STEREO;
  codec_->time_base = {1, kSampleRate};
  if (format == Format::aac) codec_->bit_rate = kBitRate;
  codec_->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
  check(avcodec_open2(codec_.get(), codec, nullptr), kWriteFailed);
  stream_ = &file_.add_stream(*codec_);
  block_.reset(allocated(av_frame_alloc()));
}

void SoundStream::add(const float* samples, std::int64_t frames) {
  waiting_.insert(waiting_.end(), samples, samples + frames * 2);
  const std::int64_t size = codec_->frame_size > 0 ? codec_->frame_size : 1024;
  while (static_cast<std::int64_t>(waiting_.size()) >= size * 2) encode_block(size);
}

/// Encodes the first `frames` of the waiting samples.
void SoundStream::encode_block(std::int64_t frames) {
  av_frame_unref(block_.get());
  block_->format = codec_->sample_fmt;
  block_->sample_rate = kSampleRate;
  block_->nb_samples = static_cast<int>(frames);
  check(av_channel_layout_copy(&block_->ch_layout, &codec_->ch_layout), kWriteFailed);
  check(av_frame_get_buffer(block_.get(), 0), kWriteFailed);
  if (codec_->sample_fmt == AV_SAMPLE_FMT_S16) {
    convert<std::int16_t>(waiting_, frames * 2, 32'767, block_->data[0]);
  } else {
    convert<std::int32_t>(waiting_, frames * 2, 2'147'483'647, block_->data[0]);
  }
  waiting_.erase(waiting_.begin(), waiting_.begin() + frames * 2);
  block_->pts = written_;
  written_ += frames;
  file_.encode(*codec_, *stream_, block_.get());
}

void SoundStream::finish() {
  if (!waiting_.empty()) encode_block(static_cast<std::int64_t>(waiting_.size()) / 2);
  file_.encode(*codec_, *stream_, nullptr);
}

}  // namespace editor
