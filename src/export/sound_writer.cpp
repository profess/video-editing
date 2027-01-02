#include "export/sound_writer.hpp"

namespace editor {

SoundWriter::SoundWriter(const std::filesystem::path& path, ExportOptions::SoundFormat format)
    : file_(path, format == ExportOptions::SoundFormat::wav ? "wav" : "ipod"),
      sound_(file_, format == ExportOptions::SoundFormat::wav ? SoundStream::Format::pcm
                                                              : SoundStream::Format::aac) {
  // For M4A, so that it can play while it loads. For long WAVs, whose length needs 64 bits.
  const bool wav = format == ExportOptions::SoundFormat::wav;
  file_.begin(wav ? "rf64" : "movflags", wav ? "auto" : "+faststart");
}

void SoundWriter::add_sound(const float* samples, std::int64_t frames) {
  sound_.add(samples, frames);
}

void SoundWriter::finish() {
  sound_.finish();
  file_.finish();
}

}  // namespace editor
