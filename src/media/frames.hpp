// Single video frames as JPEG, for shot captions and for the agent's eyes.
#pragma once

#include <filesystem>
#include <map>
#include <string>

#include "footage/frame_source.hpp"

namespace editor {

/// The first frame at or after `source_ms`, 384 pixels wide. Of a still it is the picture at any
/// time, its transparent parts on grey. Throws FrameUnavailable.
std::string grab_frame(const std::filesystem::path& path, Ms source_ms);

/// Frames of the project's assets from their files.
class AssetFrames : public FrameSource {
 public:
  explicit AssetFrames(std::map<std::string, std::filesystem::path> files)
      : files_(std::move(files)) {}

  std::string frame(const std::string& asset_id, Ms source_ms) override;

 private:
  std::map<std::string, std::filesystem::path> files_;
};

}  // namespace editor
