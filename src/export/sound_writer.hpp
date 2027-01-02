// Writes only the sound: AAC as M4A, or a WAV with 24 bits.
#pragma once

#include <filesystem>

#include "export/encoded_file.hpp"
#include "export/export_options.hpp"
#include "export/writer.hpp"

namespace editor {

class SoundWriter : public Writer {
 public:
  SoundWriter(const std::filesystem::path& path, ExportOptions::SoundFormat format);

  void add_picture(const std::uint8_t*) override {}
  void add_sound(const float* samples, std::int64_t frames) override;
  void finish() override;

 private:
  EncodedFile file_;
  SoundStream sound_;
};

}  // namespace editor
