#include "agent/prompts/library_summary.hpp"

#include <set>

#include "agent/prompts/footage_log.hpp"
#include "document/text.hpp"
#include "footage/layer_state.hpp"
#include "footage/search.hpp"

namespace editor {
namespace {

constexpr std::size_t kMaxCharacters = 4'000;
/// Room for the line about files that didn't fit.
constexpr std::size_t kMoreFiles = 60;
constexpr std::size_t kMaxCaption = 100;
constexpr std::size_t kMaxSpeech = 80;

std::string speech_part(const Layer<TranscriptData>& speech) {
  const bool partly = layer_state(speech) == LayerState::partly;
  const TranscriptData* data = speech.available();
  if (!data || data->sentences.empty() || (!partly && !speech.ready())) {
    return "speech: " + describe(speech) + ".";
  }
  std::string begins;
  for (const Sentence& sentence : data->sentences) {
    if (!begins.empty()) begins += " ";
    begins += sentence.text;
    if (character_count(begins) > kMaxSpeech) break;
  }
  return "speech from " + std::to_string(data->sentences.front().start_ms) + " ms, begins " +
         excerpt(begins, kMaxSpeech) + (partly ? ", " + describe(speech) : "") + ".";
}

std::string shots_part(const FootageLayers& layers) {
  const ShotsData* data = layers.shots.ready();
  if (!data || data->items.empty()) return "shots: " + describe(layers.shots) + ".";
  const std::size_t count = data->items.size();
  std::string text = std::to_string(count) + (count == 1 ? " shot" : " shots");
  const CaptionsData* captions = layers.captions.available();
  const LayerState known = layer_state(layers.captions);
  if (!captions || (known != LayerState::indexed && known != LayerState::partly)) {
    return text + ", descriptions: " + describe(layers.captions) + ".";
  }
  std::vector<std::string> described;
  for (const auto& caption : captions->captions) {
    if (caption && !caption->empty()) described.push_back(*caption);
  }
  if (known == LayerState::partly) {
    text += ", " + describe(layers.captions);
  } else if (described.size() < count) {
    text += ", " + std::to_string(described.size()) + " described";
  }
  text += count == 1 ? ": " : ", for example: ";
  std::string separator;
  for (const std::size_t i : std::set{std::size_t{0}, described.size() / 2, described.size() - 1}) {
    text += separator + excerpt(described[i], kMaxCaption);
    separator = "; ";
  }
  return text;
}

std::string picture_part(const FootageLayers& layers) {
  const CaptionsData* captions = layers.captions.ready();
  if (!captions || captions->captions.empty() || !captions->captions.front()) {
    return "picture, description: " + describe(layers.captions) + ".";
  }
  return "picture: " + excerpt(*captions->captions.front(), kMaxCaption);
}

}  // namespace

std::string library_summary(const std::vector<AssetInfo>& assets, const FootageIndexes& indexes) {
  if (assets.empty()) return "(none)";
  std::string summary;
  std::size_t used = 0;
  for (std::size_t i = 0; i < assets.size(); ++i) {
    const FootageLayers& layers = layers_of(indexes, assets[i].id);
    const std::string line =
        std::string(i > 0 ? "\n" : "") + "- " + assets[i].original_filename + " (asset " +
        assets[i].id + "): " +
        (assets[i].is_still ? picture_part(layers)
                            : speech_part(layers.transcript) + " " + shots_part(layers));
    used += character_count(line);
    if (used + (i + 1 < assets.size() ? kMoreFiles : 0) > kMaxCharacters) {
      return summary + (i > 0 ? "\n" : "") + "…and " + std::to_string(assets.size() - i) +
             " more files: use search_footage.";
    }
    summary += line;
  }
  return summary;
}

}  // namespace editor
