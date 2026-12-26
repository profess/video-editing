// Where the agent's frames come from. The media layer implements it; tests fake it.
#pragma once

#include <stdexcept>
#include <string>

#include "document/document.hpp"

namespace editor {

/// No frame could be decoded at that time, for example at or past the end of the file.
struct FrameUnavailable : std::runtime_error {
  using std::runtime_error::runtime_error;
};

struct FrameSource {
  virtual ~FrameSource() = default;
  /// A JPEG of the asset's frame at `source_ms`. Throws FrameUnavailable.
  virtual std::string frame(const std::string& asset_id, Ms source_ms) = 0;
};

}  // namespace editor
