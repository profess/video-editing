// Writes an animated GIF that plays over and over, without sound.
#pragma once

#include <filesystem>
#include <memory>

#include "export/export_options.hpp"
#include "export/writer.hpp"

namespace editor {

class GifWriter : public Writer {
 public:
  GifWriter(const std::filesystem::path& path, Size size, int fps, std::int64_t frames);
  ~GifWriter() override;

  /// A GIF has at most 15 pictures per second: of the project's frames every n-th.
  static std::int64_t every(int fps) { return (fps + 14) / 15; }

  void add_picture(const std::uint8_t* rgba) override;
  void add_sound(const float*, std::int64_t) override {}
  void finish() override;

 private:
  struct State;
  std::unique_ptr<State> state_;
};

}  // namespace editor
