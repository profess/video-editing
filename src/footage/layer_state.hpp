// What the agent is told about a layer. The five stored statuses would need interpretation.
#pragma once

#include <string>

#include "footage/footage.hpp"

namespace editor {

enum class LayerState {
  indexed,
  partly,   ///< there is data, but not for the whole file
  not_yet,  ///< still to be made
  none,     ///< there is nothing of this kind in the file
  unknown,  ///< indexing failed
};

LayerState layer_state(const Layer<SilencesData>& silences);
LayerState layer_state(const Layer<TranscriptData>& speech);
LayerState layer_state(const Layer<ShotsData>& shots);
LayerState layer_state(const Layer<CaptionsData>& captions);

/// "indexed", "not indexed yet", "none", "unknown: indexing failed", or how far a partly made
/// layer goes: "indexed up to 60000 ms, the rest is not indexed yet".
std::string describe(const Layer<TranscriptData>& speech);
std::string describe(const Layer<ShotsData>& shots);
/// As above, or "180 of 412 shots described, the rest not yet".
std::string describe(const Layer<CaptionsData>& captions);

}  // namespace editor
