#include "footage/footage.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

#include "document/properties.hpp"
#include "document/text.hpp"
#include "document/time_map.hpp"
#include "document/timeline.hpp"
#include "footage/layer_state.hpp"
#include "footage/tokens.hpp"

namespace editor {
namespace {

std::vector<std::string> pending_layers(const FootageLayers& layers) {
  std::vector<std::string> names;
  const auto add = [&](const auto& layer, const char* name) {
    if (layer_state(layer) == LayerState::not_yet) names.emplace_back(name);
  };
  add(layers.silences, "silences");
  add(layers.transcript, "transcript");
  add(layers.shots, "shots");
  add(layers.captions, "captions");
  return names;
}

void add_partly(const std::string& file, const FootageLayers& layers,
                std::vector<TimelineFootage::Partly>& out) {
  if (std::ranges::find(out, file, &TimelineFootage::Partly::file) != out.end()) return;
  if (layer_state(layers.transcript) == LayerState::partly) {
    out.push_back({file, "transcript", "speech " + describe(layers.transcript)});
  }
  if (layer_state(layers.captions) == LayerState::partly) {
    out.push_back({file, "captions", describe(layers.captions)});
  }
}

/// Clamps a source range to the clip and turns it into timeline ms; null if outside the clip.
std::optional<std::pair<Ms, Ms>> clip_range(const Clip& clip, Ms start, Ms end) {
  const Ms from = std::max(start, clip.source_in_ms);
  const Ms to = std::min(end, clip.source_out_ms);
  if (to <= from) return std::nullopt;
  const std::pair range(timeline_at(clip, from), timeline_at(clip, to));
  if (range.first == range.second) return std::nullopt;  // too short to be seen at a high speed
  return range;
}

void add_silences(const Clip& clip, const SilencesData& data, std::vector<Silence>& out) {
  for (const Silence& silence : data.items) {
    const auto range = clip_range(clip, silence.start_ms, silence.end_ms);
    if (!range) continue;
    if (!out.empty() && out.back().end_ms == range->first) {
      out.back().end_ms = range->second;  // silences touching across adjacent clips merge
    } else {
      out.push_back({range->first, range->second});
    }
  }
}

/// Keeps the words whose midpoint lies inside the clip, so each belongs to one clip. The times of
/// a word that a cut runs through end at the cut.
void add_sentences(const Clip& clip, const TranscriptData& data,
                   std::vector<TimelineSentence>& out) {
  const bool spaced = is_spaced(data.language);
  for (const Sentence& sentence : data.sentences) {
    TimelineSentence kept;
    kept.spaced = spaced;
    for (const Word& word : sentence.words) {
      const Ms middle = (word.start_ms + word.end_ms) / 2;
      if (middle < clip.source_in_ms || middle >= clip.source_out_ms) continue;
      const auto range = clip_range(clip, word.start_ms, word.end_ms);
      if (!range) continue;
      kept.words.push_back({range->first, range->second, word.text});
      kept.text += word.text;
    }
    if (kept.words.empty()) continue;
    kept.start_ms = kept.words.front().start_ms;
    kept.end_ms = kept.words.back().end_ms;
    kept.text = strip(kept.text);
    out.push_back(std::move(kept));
  }
}

void add_shots(const Clip& clip, const ShotsData& data, const CaptionsData* captions,
               std::vector<Shot>& out) {
  const auto own = static_cast<std::ptrdiff_t>(out.size());
  for (std::size_t i = 0; i < data.items.size(); ++i) {
    const auto range = timeline_range(clip, data.items[i].start_ms, data.items[i].end_ms);
    if (!range || range->first == range->second) continue;  // not seen, or too short
    const bool captioned = captions && i < captions->captions.size();
    out.push_back({range->first, range->second, captioned ? captions->captions[i] : std::nullopt});
  }
  // A clip can show them in another order.
  std::ranges::stable_sort(out.begin() + own, out.end(), {}, &Shot::start_ms);
}

}  // namespace

std::vector<Word> TimelineFootage::words() const {
  std::vector<Word> all;
  for (const Sentence& sentence : sentences) {
    all.insert(all.end(), sentence.words.begin(), sentence.words.end());
  }
  return all;
}

std::vector<std::string> TimelineFootage::waiting_for(const std::string& layer) const {
  std::vector<std::string> files;
  for (const auto& [file, layers] : pending) {
    if (std::ranges::find(layers, layer) != layers.end()) files.push_back(file);
  }
  return files;
}

std::vector<std::string> TimelineFootage::partly_indexed(const std::string& layer) const {
  std::vector<std::string> texts;
  for (const Partly& part : partly) {
    if (part.layer == layer) texts.push_back(part.file + ": " + part.text);
  }
  return texts;
}

TimelineFootage map_to_timeline(const Track& track, const FootageIndexes& indexes) {
  const std::vector<Clip>* clips = clips_of(track);
  if (!clips) throw std::logic_error("footage requires a video or audio track");
  TimelineFootage result;
  for (const Clip& clip : *clips) {   // sorted by start
    if (is_disabled(clip)) continue;  // nobody sees or hears it
    const auto found = indexes.find(clip.asset_id);
    if (found == indexes.end()) continue;
    const std::string& filename = found->second.filename;
    const FootageLayers& layers = found->second.layers;
    if (auto missing = pending_layers(layers); !missing.empty()) {
      result.pending.emplace(filename, std::move(missing));  // the first file of a name wins
    }
    add_partly(filename, layers, result.partly);
    // Nobody hears what is much too fast or slow, or understands what runs backwards. A muted
    // clip's words may still be meant.
    const bool heard = words_are_heard(clip);
    if (const auto* data = layers.silences.available(); data && heard)
      add_silences(clip, *data, result.silences);
    if (const auto* data = layers.transcript.available(); data && heard) {
      add_sentences(clip, *data, result.sentences);
    }
    if (const auto* data = layers.shots.available(); data && is_video(track)) {
      add_shots(clip, *data, layers.captions.available(), result.shots);
    }
  }
  return result;
}

}  // namespace editor
