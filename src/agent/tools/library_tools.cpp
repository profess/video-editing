// What is in the files of the library, also those that are not on the timeline.
#include <algorithm>
#include <string>

#include "agent/prompts/footage_log.hpp"
#include "agent/tools/perception_common.hpp"
#include "agent/tools/perception_specs.hpp"
#include "footage/layer_state.hpp"
#include "footage/search.hpp"

namespace editor {
namespace {

using rfl::DefaultVal;
using rfl::Description;
using rfl::Generic;
using Object = rfl::Generic::Object;
using Array = rfl::Generic::Array;

// --- search_footage ---

struct SearchFootageParams {
  Description<"Words to look for.", rfl::Validator<std::string, Characters<1, 200>>> query =
      rfl::Validator<std::string, Characters<1, 200>>("x");
  using Kind = Description<"What to search: what is said, or what is shown.",
                           rfl::Literal<"any", "speech", "shots">>;
  DefaultVal<Kind> kind = Kind(rfl::Literal<"any", "speech", "shots">::make<"any">());
  Description<"Only these files. Default: all.", std::optional<std::vector<std::string>>> asset_ids;
  using Limit = Description<"Most matches to return (1-50).", IntBetween<1, 50>>;
  DefaultVal<Limit> limit = Limit(IntBetween<1, 50>(20));
};

const AssetInfo& known_asset(const PerceptionContext& context, const std::string& op,
                             const std::string& id, const std::string& field) {
  const AssetInfo* asset = find_asset(context.assets, id);
  if (!asset) throw OperationError(op, "asset_not_found", "no asset " + id, field);
  return *asset;
}

PerceptionResult search_footage_tool(const ProjectDocument& document, const SearchFootageParams& p,
                                     PerceptionContext& context) {
  FootageQuery query{.text = raw(p.query), .limit = static_cast<std::size_t>(raw(p.limit))};
  const std::string kind = p.kind.value().value().name();
  if (kind == "speech") query.kind = FootageQuery::Kind::speech;
  if (kind == "shots") query.kind = FootageQuery::Kind::shots;
  query.asset_ids = p.asset_ids.value().value_or(std::vector<std::string>());
  for (std::size_t i = 0; i < query.asset_ids.size(); ++i) {
    known_asset(context, "search_footage", query.asset_ids[i], "asset_ids." + std::to_string(i));
  }
  const FootageSearch found = search_footage(query, document, context.assets, context.footage);

  Array matches;
  for (const FootageMatch& match : found.matches) {
    Array shown;
    for (const FootageMatch::Shown& part : match.on_timeline) {
      shown.push_back(object(
          {{"track_id", part.track_id}, {"start_ms", part.start_ms}, {"end_ms", part.end_ms}}));
    }
    matches.push_back(object({{"asset_id", match.asset_id},
                              {"filename", match.filename},
                              {"kind", match.kind},
                              {"source_in_ms", match.source_in_ms},
                              {"source_out_ms", match.source_out_ms},
                              {"text", match.text},
                              {"on_timeline", shown}}));
  }
  Object data;
  data["matches"] = Generic(matches);
  data["total"] = Generic(static_cast<std::int64_t>(found.total));
  data["not_indexed_yet"] = Generic(to_array(found.not_indexed_yet));
  data["indexing_failed"] = Generic(to_array(found.indexing_failed));
  if (!found.partly_indexed.empty()) {
    data["partly_indexed"] = Generic(to_array(found.partly_indexed));
  }
  if (found.empty_query) {
    data["note"] = Generic("the query has no words");
  } else if (found.matches.empty()) {
    std::string note = "nothing found; try other words, or get_asset_footage to read a whole file.";
    if (!found.not_indexed_yet.empty() || !found.indexing_failed.empty()) {
      note += " Some files could not be searched.";
    }
    if (!found.partly_indexed.empty()) note += " Some files could be searched only in part.";
    data["note"] = Generic(note);
  }
  return {Generic(data), {}};
}

// --- get_asset_footage ---

struct GetAssetFootageParams {
  Description<"Id of the file.", std::string> asset_id;
  Description<"Start inside the file (ms). Default: its start.", std::optional<Time>> source_in_ms;
  Description<"End inside the file (ms). Default: its end.", std::optional<Time>> source_out_ms;
};

PerceptionResult get_asset_footage(const ProjectDocument& /*document*/,
                                   const GetAssetFootageParams& p, PerceptionContext& context) {
  const std::string op = "get_asset_footage";
  const AssetInfo& asset = known_asset(context, op, p.asset_id.value(), "asset_id");
  const auto& from = p.source_in_ms.value();
  const auto& to = p.source_out_ms.value();
  const Ms start = from ? from->value() : 0;
  if (start >= asset.duration_ms) {
    throw OperationError(op, "params_invalid",
                         "source_in_ms is not inside the file, which is " +
                             std::to_string(asset.duration_ms) + " ms long",
                         "source_in_ms");
  }
  const Ms end = to ? std::min(to->value(), asset.duration_ms) : asset.duration_ms;
  if (end <= start) {
    throw OperationError(op, "params_invalid", "source_out_ms must be greater than source_in_ms",
                         "source_out_ms");
  }
  const SourceLog log = format_source_log(asset_footage(asset, context.footage, start, end));
  const FootageLayers& layers = layers_of(context.footage, asset.id);
  Object data;
  data["asset_id"] = Generic(asset.id);
  data["filename"] = Generic(asset.original_filename);
  data["log"] = Generic(log.text);
  data["speech"] = Generic(describe(layers.transcript));
  data["shots"] = Generic(describe(layers.shots));
  data["captions"] = Generic(describe(layers.captions));
  if (log.truncated_at_ms) data["truncated_at_ms"] = Generic(*log.truncated_at_ms);
  return {Generic(data), {}};
}

}  // namespace

PerceptionTool search_footage_spec() {
  return tool<SearchFootageParams>(
      "search_footage",
      "Search all files of the library, also those that are not on the timeline, for what is "
      "said (speech) or shown (shot descriptions). Returns the best matches with source times "
      "that add_clip takes, and where they already are on the timeline. It compares words: if "
      "nothing fits, try other words for the same thing.",
      search_footage_tool);
}

PerceptionTool get_asset_footage_spec() {
  return tool<GetAssetFootageParams>(
      "get_asset_footage",
      "Read what is in one file of the library: its shots, speech and silences, in source "
      "times. Optionally only between source_in_ms and source_out_ms.",
      get_asset_footage);
}

}  // namespace editor
