// Finding footage in the files of the project, also in those that are not on the timeline.
// All times here are source ms (plan 14 §2.1).
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "document/timeline.hpp"
#include "footage/footage.hpp"

namespace editor {

/// What the agent is told about a layer. The five stored statuses would need interpretation.
enum class LayerState {
  indexed,
  not_yet,  ///< still to be made
  none,     ///< there is nothing of this kind in the file
  unknown,  ///< indexing failed
};

LayerState layer_state(const Layer<TranscriptData>& speech);
LayerState layer_state(const Layer<ShotsData>& shots);
LayerState layer_state(const Layer<CaptionsData>& captions);
/// "indexed", "not indexed yet", "none" or "unknown: indexing failed".
const char* describe(LayerState state);

struct FootageQuery {
  enum class Kind { any, speech, shots };

  std::string text;
  Kind kind = Kind::any;
  /// Empty: every file.
  std::vector<std::string> asset_ids;
  std::size_t limit = 20;
};

struct FootageMatch {
  /// Where a part of the match is on the timeline now.
  struct Shown {
    std::string track_id;
    Ms start_ms = 0;
    Ms end_ms = 0;
  };

  std::string asset_id;
  std::string filename;
  std::string kind;  // "speech" or "shots"
  Ms source_in_ms = 0;
  Ms source_out_ms = 0;
  std::string text;
  std::vector<Shown> on_timeline;
};

struct FootageSearch {
  /// Best first, at most `limit` of `total`.
  std::vector<FootageMatch> matches;
  std::size_t total = 0;
  /// Searched files whose layer is missing, by name.
  std::vector<std::string> not_indexed_yet;
  std::vector<std::string> indexing_failed;
  /// The query has no words at all.
  bool empty_query = false;
};

/// Sentences and shot captions with at least half of the query's words.
FootageSearch search_footage(const FootageQuery& query, const ProjectDocument& document,
                             const std::vector<AssetInfo>& assets, const FootageIndexes& indexes);

/// One file's footage from `source_in_ms` to `source_out_ms`. Its times are source times.
TimelineFootage asset_footage(const AssetInfo& asset, const FootageIndexes& indexes,
                              Ms source_in_ms, Ms source_out_ms);

/// The file's index, or an empty one.
const FootageLayers& layers_of(const FootageIndexes& indexes, const std::string& asset_id);

}  // namespace editor
