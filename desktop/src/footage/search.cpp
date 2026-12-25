#include "footage/search.hpp"

#include <algorithm>
#include <set>
#include <tuple>
#include <utility>

#include "footage/tokens.hpp"

namespace editor {
namespace {

using Tokens = std::vector<std::u32string>;

template <class Data, class IsEmpty>
LayerState state_of(const Layer<Data>& layer, const IsEmpty& is_empty) {
  if (layer.is_pending()) return LayerState::not_yet;
  if (layer.status == LayerStatus::failed) return LayerState::unknown;
  const Data* data = layer.ready();
  return !data || is_empty(*data) ? LayerState::none : LayerState::indexed;
}

/// "dogs" finds "dog".
void drop_plural(Tokens& tokens) {
  for (std::u32string& token : tokens) {
    if (token.size() > 3 && token.ends_with(U's') && !token.ends_with(U"ss")) token.pop_back();
  }
}

/// The query's words that are worth looking for, each once.
std::set<std::u32string> important(const Tokens& query) {
  static const std::set<std::u32string> ignored = {U"a",   U"an",   U"and", U"at", U"i",    U"in",
                                                   U"is",  U"it",   U"of",  U"on", U"or",   U"that",
                                                   U"the", U"this", U"to",  U"we", U"with", U"you"};
  Tokens kept = query;
  std::erase_if(kept, [](const std::u32string& token) { return ignored.contains(token); });
  if (kept.empty()) kept = query;
  drop_plural(kept);
  return {kept.begin(), kept.end()};
}

struct Candidate {
  bool whole_phrase = false;
  std::size_t found = 0;
  std::size_t file = 0;
  int kind = 0;  // speech before shots
  FootageMatch match;
};

class Search {
 public:
  explicit Search(const std::string& text) : phrase_(normalize_tokens(text)) {
    wanted_ = important(phrase_);
    drop_plural(phrase_);
  }

  bool is_empty() const { return phrase_.empty(); }

  void look_at(FootageMatch unit, std::size_t file, int kind) {
    Tokens tokens = normalize_tokens(unit.text);
    drop_plural(tokens);
    const std::set<std::u32string> present(tokens.begin(), tokens.end());
    const auto found = static_cast<std::size_t>(std::ranges::count_if(
        wanted_, [&](const std::u32string& token) { return present.contains(token); }));
    if (found == 0 || 2 * found < wanted_.size()) return;
    const bool whole = !std::ranges::search(tokens, phrase_).empty();
    found_.push_back({whole, found, file, kind, std::move(unit)});
  }

  std::vector<Candidate> sorted() && {
    std::ranges::stable_sort(found_, {}, [](const Candidate& c) {
      return std::tuple(!c.whole_phrase, -static_cast<std::ptrdiff_t>(c.found), c.file,
                        c.match.source_in_ms, c.kind);
    });
    return std::move(found_);
  }

 private:
  Tokens phrase_;
  std::set<std::u32string> wanted_;
  std::vector<Candidate> found_;
};

std::vector<FootageMatch::Shown> shown_parts(const ProjectDocument& document,
                                             const FootageMatch& match) {
  std::vector<FootageMatch::Shown> shown;
  for (const Track& track : document.tracks) {
    const std::vector<Clip>* clips = clips_of(track);
    if (!clips) continue;
    for (const Clip& clip : *clips) {
      if (clip.asset_id != match.asset_id) continue;
      const Ms from = std::max(match.source_in_ms, clip.source_in_ms);
      const Ms to = std::min(match.source_out_ms, clip.source_out_ms);
      const Ms offset = clip.timeline_start_ms - clip.source_in_ms;
      if (from < to) shown.push_back({track_id(track), from + offset, to + offset});
    }
  }
  return shown;
}

}  // namespace

LayerState layer_state(const Layer<TranscriptData>& speech) {
  return state_of(speech, [](const TranscriptData& data) { return data.sentences.empty(); });
}
LayerState layer_state(const Layer<ShotsData>& shots) {
  return state_of(shots, [](const ShotsData& data) { return data.items.empty(); });
}
LayerState layer_state(const Layer<CaptionsData>& captions) {
  return state_of(captions, [](const CaptionsData& data) {
    return std::ranges::none_of(data.captions,
                                [](const auto& caption) { return !caption.value_or("").empty(); });
  });
}

const char* describe(LayerState state) {
  switch (state) {
    case LayerState::indexed:
      return "indexed";
    case LayerState::not_yet:
      return "not indexed yet";
    case LayerState::none:
      return "none";
    case LayerState::unknown:
      return "unknown: indexing failed";
  }
  return "";
}

const FootageLayers& layers_of(const FootageIndexes& indexes, const std::string& asset_id) {
  static const FootageLayers nothing;
  const auto found = indexes.find(asset_id);
  return found == indexes.end() ? nothing : found->second.layers;
}

FootageSearch search_footage(const FootageQuery& query, const ProjectDocument& document,
                             const std::vector<AssetInfo>& assets, const FootageIndexes& indexes) {
  FootageSearch result;
  Search search(query.text);
  result.empty_query = search.is_empty();
  const bool speech = query.kind != FootageQuery::Kind::shots;
  const bool shots = query.kind != FootageQuery::Kind::speech;

  for (std::size_t file = 0; file < assets.size(); ++file) {
    const AssetInfo& asset = assets[file];
    if (!query.asset_ids.empty() &&
        std::ranges::find(query.asset_ids, asset.id) == query.asset_ids.end()) {
      continue;
    }
    const FootageLayers& layers = layers_of(indexes, asset.id);
    std::vector<LayerState> states;
    if (speech) states.push_back(layer_state(layers.transcript));
    if (shots) {
      states.push_back(layer_state(layers.shots));
      states.push_back(layer_state(layers.captions));
    }
    const auto has = [&](LayerState state) {
      return std::ranges::find(states, state) != states.end();
    };
    if (has(LayerState::not_yet)) result.not_indexed_yet.push_back(asset.original_filename);
    if (has(LayerState::unknown)) result.indexing_failed.push_back(asset.original_filename);
    if (search.is_empty()) continue;

    const auto unit = [&](const char* kind, Ms start, Ms end, const std::string& text) {
      return FootageMatch{.asset_id = asset.id,
                          .filename = asset.original_filename,
                          .kind = kind,
                          .source_in_ms = start,
                          .source_out_ms = std::min(end, asset.duration_ms),
                          .text = text,
                          .on_timeline = {}};
    };
    if (const TranscriptData* data = layers.transcript.ready(); data && speech) {
      for (const Sentence& said : data->sentences) {
        search.look_at(unit("speech", said.start_ms, said.end_ms, said.text), file, 0);
      }
    }
    const ShotsData* found = layers.shots.ready();
    const CaptionsData* captions = layers.captions.ready();
    if (!shots || !found || !captions) continue;
    for (std::size_t i = 0; i < std::min(found->items.size(), captions->captions.size()); ++i) {
      if (const auto& caption = captions->captions[i]; caption && !caption->empty()) {
        search.look_at(unit("shots", found->items[i].start_ms, found->items[i].end_ms, *caption),
                       file, 1);
      }
    }
  }

  std::vector<Candidate> found = std::move(search).sorted();
  result.total = found.size();
  found.resize(std::min(found.size(), query.limit));
  for (Candidate& candidate : found) {
    candidate.match.on_timeline = shown_parts(document, candidate.match);
    result.matches.push_back(std::move(candidate.match));
  }
  return result;
}

TimelineFootage asset_footage(const AssetInfo& asset, const FootageIndexes& indexes,
                              Ms source_in_ms, Ms source_out_ms) {
  // A clip that starts at its own source time: timeline times are source times then.
  const std::vector<Clip> clips = {{.id = "clip",
                                    .asset_id = asset.id,
                                    .timeline_start_ms = source_in_ms,
                                    .source_in_ms = source_in_ms,
                                    .source_out_ms = source_out_ms}};
  if (asset.has_video) {
    VideoTrack track;
    track.clips = clips;
    return map_to_timeline(track, indexes);
  }
  AudioTrack track;
  track.clips = clips;
  return map_to_timeline(track, indexes);
}

}  // namespace editor
