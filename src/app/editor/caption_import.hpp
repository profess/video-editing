// Turns a caption file into edits (plan 26 §4.7).
#pragma once

#include <string>
#include <vector>

#include "operations/apply_group.hpp"

namespace editor {

struct CaptionImport {
  /// They replace the captions there are. None if the file has no captions.
  std::vector<OperationRequest> requests;
  int count = 0;
  /// Those that were too long for a text and lost their end.
  int shortened = 0;
};

/// Throws std::runtime_error if this is no SRT or VTT file.
CaptionImport import_captions(const std::string& content, const ProjectDocument& document);

/// At most 200 letters and 3 lines, cut at a word. Returns whether something was lost.
bool shorten_caption(std::string& text);

}  // namespace editor
