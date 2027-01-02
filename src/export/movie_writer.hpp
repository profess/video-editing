// Writes a video with sound, tagged as BT.709: H.264 or HEVC by the Mac's own encoder and AAC
// into an MP4, or ProRes and PCM into a MOV.
#pragma once

#include <filesystem>
#include <memory>
#include <vector>

#include "export/caption_file.hpp"
#include "export/export_options.hpp"
#include "export/writer.hpp"

namespace editor {

class MovieWriter : public Writer {
 public:
  struct Format {
    Size size;  // both sides even
    int fps = 0;
    ExportOptions::Codec codec = ExportOptions::Codec::h264;
    ExportOptions::Quality quality = ExportOptions::Quality::normal;
  };

  /// `captions` become a track that players can switch on; only in an MP4.
  MovieWriter(const std::filesystem::path& path, const Format& format,
              const std::vector<Cue>& captions = {});
  ~MovieWriter() override;

  void add_picture(const std::uint8_t* rgba) override;
  void add_sound(const float* samples, std::int64_t frames) override;
  void finish() override;

 private:
  struct State;
  std::unique_ptr<State> state_;
};

}  // namespace editor
