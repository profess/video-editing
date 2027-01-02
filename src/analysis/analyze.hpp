// Builds an asset's footage index: silences first, then the transcript next to what is measured,
// shots and captions.
#pragma once

#include <filesystem>
#include <functional>
#include <string>

#include "analysis/transcript.hpp"
#include "footage/footage.hpp"
#include "media/media_file.hpp"
#include "model/llm.hpp"
#include "model/stop.hpp"

namespace editor {

enum class LayerName { silences, transcript, loudness, beats, shots, motion, faces, captions };

struct Analyzers {
  /// Null without a speech model: the transcript stays pending.
  Transcriber* transcriber = nullptr;
  /// Null when the model can't be reached: the captions stay pending.
  LlmClient* vision = nullptr;
  /// False: the user doesn't want faces to be looked for, and that layer stays as it is.
  bool faces = true;
  const StopFlag* stop = nullptr;
  /// Called on each thread that is started, before it works.
  std::function<void()> on_thread = nullptr;

  // Never called by two threads at once:
  /// Something new is worth saving.
  std::function<void(const FootageLayers& so_far)> on_change = nullptr;
  /// 0 to 1: 0 when a layer is begun, 1 when it has ended, also if it failed.
  std::function<void(LayerName, double)> on_progress = nullptr;
  /// What the transcriber just heard, for display only. The words come again with `on_change`.
  std::function<void(const std::string& text)> on_heard = nullptr;
};

/// Makes the layers that aren't ready in `known`. A layer that fails doesn't stop the others and
/// keeps what it has; the next call goes on from there.
/// Blocks for a while, so call it off the UI thread. Throws Stopped.
FootageLayers analyze(const std::filesystem::path& path, const MediaFacts& facts,
                      const Analyzers& analyzers, FootageLayers known = {});

/// Whether `analyze` would make a layer that nobody has tried to make yet.
bool has_work(const FootageLayers& layers, bool with_transcriber, bool with_vision,
              bool with_faces = true);

}  // namespace editor
