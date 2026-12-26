#include "agent/prompts/library_summary.hpp"

#include <set>

#include "document/text.hpp"
#include "footage/search.hpp"

namespace editor {
namespace {

constexpr std::size_t kMaxCharacters = 4'000;
/// Room for the line about files that didn't fit.
constexpr std::size_t kMoreFiles = 60;
constexpr std::size_t kMaxCaption = 100;
constexpr std::size_t kMaxSpeech = 80;

std::string quoted(const std::string& text, std::size_t most) {
  const std::u32string characters = decode_utf8(text);
  if (characters.size() <= most) return "\"" + text + "\"";
  return "\"" + strip(encode_utf8(characters.substr(0, most - 1))) + "…\"";
}

std::string speech_part(const Layer<TranscriptData>& speech) {
  const LayerState state = layer_state(speech);
  const TranscriptData* data = speech.ready();
  if (state != LayerState::indexed || !data) return std::string("speech: ") + describe(state) + ".";
  std::string begins;
  for (const Sentence& sentence : data->sentences) {
    if (!begins.empty()) begins += " ";
    begins += sentence.text;
    if (character_count(begins) > kMaxSpeech) break;
  }
  return "speech from " + std::to_string(data->sentences.front().start_ms) + " ms, begins " +
         quoted(begins, kMaxSpeech) + ".";
}

std::string shots_part(const FootageLayers& layers) {
  const LayerState state = layer_state(layers.shots);
  const ShotsData* data = layers.shots.ready();
  if (state != LayerState::indexed || !data) return std::string("shots: ") + describe(state) + ".";
  const std::size_t count = data->items.size();
  std::string text = std::to_string(count) + (count == 1 ? " shot" : " shots");
  const CaptionsData* captions = layers.captions.ready();
  if (const LayerState known = layer_state(layers.captions);
      known != LayerState::indexed || !captions) {
    return text + ", descriptions: " + describe(known) + ".";
  }
  std::vector<std::string> described;
  for (const auto& caption : captions->captions) {
    if (caption && !caption->empty()) described.push_back(*caption);
  }
  if (described.size() < count) text += ", " + std::to_string(described.size()) + " described";
  text += count == 1 ? ": " : ", for example: ";
  std::string separator;
  for (const std::size_t i : std::set{std::size_t{0}, described.size() / 2, described.size() - 1}) {
    text += separator + quoted(described[i], kMaxCaption);
    separator = "; ";
  }
  return text;
}

}  // namespace

std::string library_summary(const std::vector<AssetInfo>& assets, const FootageIndexes& indexes) {
  if (assets.empty()) return "(none)";
  std::string summary;
  std::size_t used = 0;
  for (std::size_t i = 0; i < assets.size(); ++i) {
    const FootageLayers& layers = layers_of(indexes, assets[i].id);
    const std::string line = std::string(i > 0 ? "\n" : "") + "- " + assets[i].original_filename +
                             " (asset " + assets[i].id + "): " + speech_part(layers.transcript) +
                             " " + shots_part(layers);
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
