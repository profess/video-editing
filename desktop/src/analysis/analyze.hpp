// Builds an asset's footage index: every layer, one after the other.
#pragma once

#include <filesystem>
#include <functional>

#include "agent/llm.hpp"
#include "agent/stop.hpp"
#include "analysis/transcript.hpp"
#include "footage/footage.hpp"
#include "media/media_file.hpp"

namespace editor {

enum class LayerName { silences, transcript, shots, captions };

struct Analyzers {
  /// Null without a speech model: the transcript stays pending.
  Transcriber* transcriber = nullptr;
  /// Null when the model can't be reached: the captions stay pending.
  LlmClient* vision = nullptr;
  const StopFlag* stop = nullptr;
  /// Called before each layer that is made, with those that are finished.
  std::function<void(LayerName, const FootageLayers& so_far)> on_layer = nullptr;
};

/// Makes the layers that aren't ready in `known`. A layer that fails doesn't stop the others.
/// Blocks for a while, so call it off the UI thread. Throws Stopped.
FootageLayers analyze(const std::filesystem::path& path, const MediaFacts& facts,
                      const Analyzers& analyzers, FootageLayers known = {});

/// Whether `analyze` would make a layer that nobody has tried to make yet.
bool has_work(const FootageLayers& layers, bool with_transcriber, bool with_vision);

}  // namespace editor
