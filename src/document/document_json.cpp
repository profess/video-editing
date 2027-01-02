#include "document/document_json.hpp"

#include <rfl/json.hpp>

#include "document/canvas.hpp"

namespace editor {
namespace {

/// The settings rules that span fields.
rfl::Result<ProjectDocument> check_settings(ProjectDocument document) {
  const std::int64_t width = document.settings.width.value().value();
  const std::int64_t height = document.settings.height.value().value();
  const std::int64_t fps = document.settings.fps.value().value();
  if (width % 2 != 0 || height % 2 != 0) {
    return rfl::error("settings: width and height must be even");
  }
  if (is_too_heavy(width, height, fps)) {
    return rfl::error("settings_too_heavy: width * height * fps must be at most 1920 * 1080 * 240");
  }
  return document;
}

}  // namespace

rfl::Result<ProjectDocument> parse_document(std::string_view json) {
  return rfl::json::read<ProjectDocument>(json).and_then(check_settings);
}

std::string write_document(const ProjectDocument& document) { return rfl::json::write(document); }

std::string document_schema() {
  return rfl::json::to_schema<ProjectDocument>(rfl::json::pretty) + "\n";
}

}  // namespace editor
