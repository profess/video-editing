#include "footage/layer_state.hpp"

#include <algorithm>

namespace editor {
namespace {

bool is_described(const std::optional<std::string>& caption) {
  return !caption.value_or("").empty();
}

bool is_empty(const SilencesData& data) { return data.items.empty(); }
bool is_empty(const TranscriptData& data) { return data.sentences.empty(); }
bool is_empty(const ShotsData& data) { return data.items.empty(); }
bool is_empty(const CaptionsData& data) {
  return std::ranges::none_of(data.captions, is_described);
}

/// `has_part`: an unfinished layer has something worth reading.
template <class Data>
LayerState state_of(const Layer<Data>& layer, bool has_part) {
  if (layer.is_pending()) return has_part ? LayerState::partly : LayerState::not_yet;
  if (layer.status == LayerStatus::failed) {
    return has_part ? LayerState::partly : LayerState::unknown;
  }
  const Data* data = layer.ready();
  return !data || is_empty(*data) ? LayerState::none : LayerState::indexed;
}

const char* text_of(LayerState state) {
  switch (state) {
    case LayerState::indexed:
      return "indexed";
    case LayerState::not_yet:
      return "not indexed yet";
    case LayerState::none:
      return "none";
    case LayerState::partly:  // said with numbers
    case LayerState::unknown:
      return "unknown: indexing failed";
  }
  return "";
}

}  // namespace

LayerState layer_state(const Layer<SilencesData>& silences) { return state_of(silences, false); }
LayerState layer_state(const Layer<TranscriptData>& speech) {
  // Also without a sentence: that nothing was said so far is known.
  return state_of(speech, speech.available() && speech.covered_ms.value_or(0) > 0);
}
LayerState layer_state(const Layer<ShotsData>& shots) { return state_of(shots, false); }
LayerState layer_state(const Layer<CaptionsData>& captions) {
  return state_of(captions, captions.available() && !is_empty(*captions.available()));
}

std::string describe(const Layer<TranscriptData>& speech) {
  const LayerState state = layer_state(speech);
  if (state != LayerState::partly) return text_of(state);
  return "indexed up to " + std::to_string(speech.covered_ms.value_or(0)) + " ms, the rest is " +
         (speech.is_pending() ? "not indexed yet" : "unknown: indexing failed");
}

std::string describe(const Layer<ShotsData>& shots) { return text_of(layer_state(shots)); }

std::string describe(const Layer<CaptionsData>& captions) {
  const LayerState state = layer_state(captions);
  if (state != LayerState::partly) return text_of(state);
  const auto& all = captions.available()->captions;
  return std::to_string(std::ranges::count_if(all, is_described)) + " of " +
         std::to_string(all.size()) + " shots described, the rest " +
         (captions.is_pending() ? "not yet" : "is unknown: indexing failed");
}

}  // namespace editor
