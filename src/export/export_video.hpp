// Turns a project into a file (plan 13 §2.4, plan 26). Every frame is drawn as in the preview.
#pragma once

#include <filesystem>
#include <functional>
#include <vector>

#include "engine/preview.hpp"
#include "export/export_options.hpp"

namespace editor {

/// A copy of everything, so that editing can go on meanwhile.
struct ExportRequest {
  ProjectDocument document;
  std::vector<AssetInfo> assets;
  MediaFiles files;
  std::filesystem::path output;
  ExportOptions options = {};
};

/// The file for the captions beside the output; empty if the options ask for none.
std::filesystem::path caption_file_of(const std::filesystem::path& output,
                                      const ExportOptions& options);

/// Throws std::runtime_error with a reason for the user if this can't be exported.
void check_export(const ProjectDocument& document, const std::vector<AssetInfo>& assets,
                  const ExportOptions& options);

/// Blocks until the file is there; call it off the UI thread. `on_progress` gets 0 to 1 and
/// returns whether to go on. Returns false if it was told to stop. Replaces an existing file, but
/// only by a finished one. Throws std::runtime_error with a reason for the user.
bool export_video(const ExportRequest& request, const std::function<bool(double)>& on_progress);

}  // namespace editor
