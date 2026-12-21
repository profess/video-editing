// Builds an asset's footage index: every layer, one after the other.
#pragma once

#include <filesystem>

#include "agent/llm.hpp"
#include "analysis/transcript.hpp"
#include "footage/footage.hpp"
#include "media/media_file.hpp"

namespace editor {

struct Analyzers {
  /// Null without a speech model: the transcript stays pending.
  Transcriber* transcriber = nullptr;
  /// Null when the model can't be reached: the captions stay pending.
  LlmClient* vision = nullptr;
};

/// A layer that fails doesn't stop the others. Blocks for a while, so call it off the UI thread.
FootageLayers analyze(const std::filesystem::path& path, const MediaFacts& facts,
                      const Analyzers& analyzers);

}  // namespace editor
