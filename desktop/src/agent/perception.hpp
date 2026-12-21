// Perception tools: read-only tools that let the agent look at the footage.
//
// They are not operations: they read the footage index and grab frames, and never change the
// document. All their times are timeline ms of the current working document.
#pragma once

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "footage/footage.hpp"
#include "footage/frame_source.hpp"
#include "operations/operation.hpp"

namespace editor {

/// What perception tools need during one agent run.
struct PerceptionContext {
  FootageIndexes footage;
  /// Null for a model that can't see images.
  FrameSource* frames = nullptr;
  int view_calls_left = 0;
};

struct FrameImage {
  std::string label;
  std::string jpeg;
};

struct PerceptionResult {
  rfl::Generic data;
  /// Shown to the model in a user message after the tool results.
  std::vector<FrameImage> images;
};

struct PerceptionTool {
  std::string name;
  std::string description;
  rfl::Generic params_schema;
  /// Returns images, so it is offered only to a model that accepts them.
  bool needs_vision = false;
  /// Checks the arguments and runs the tool. Throws OperationError as operations do.
  std::function<PerceptionResult(const ProjectDocument&, const rfl::Generic&, PerceptionContext&)>
      run;
};

/// Every perception tool, in the order the agent sees them.
const std::vector<PerceptionTool>& perception_tools();

/// Lowercase words without punctuation; apostrophes inside words are kept.
std::vector<std::u32string> normalize_tokens(const std::string& text);

}  // namespace editor
