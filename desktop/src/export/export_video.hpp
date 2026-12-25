// Turns a project into an MP4 (plan 13 §2.4). Every frame is drawn as in the preview.
#pragma once

#include <filesystem>
#include <functional>
#include <vector>

#include "engine/preview.hpp"

namespace editor {

/// A copy of everything, so that editing can go on meanwhile.
struct ExportRequest {
  ProjectDocument document;
  std::vector<AssetInfo> assets;
  MediaFiles files;
  std::filesystem::path output;
};

/// Blocks until the file is there; call it off the UI thread. `on_progress` gets 0 to 1 and
/// returns whether to go on. Returns false if it was told to stop. Replaces an existing file, but
/// only by a finished one. Throws std::runtime_error with a reason for the user.
bool export_video(const ExportRequest& request, const std::function<bool(double)>& on_progress);

}  // namespace editor
