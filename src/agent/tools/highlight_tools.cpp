// The most intense moments of the library's videos.
#include <algorithm>
#include <cmath>

#include "agent/tools/perception_common.hpp"
#include "agent/tools/perception_specs.hpp"
#include "footage/highlights.hpp"
#include "footage/search.hpp"

namespace editor {
namespace {

using rfl::DefaultVal;
using rfl::Description;
using rfl::Generic;
using Object = rfl::Generic::Object;
using Array = rfl::Generic::Array;

struct FindHighlightsParams {
  Description<"Only these files. Default: all with video.", std::optional<std::vector<std::string>>>
      asset_ids;
  using Gap = Description<"Least time between two moments of a file (ms).", IntBetween<0, 60'000>>;
  DefaultVal<Gap> min_gap_ms = Gap(IntBetween<0, 60'000>(2000));
  using Limit = Description<"Most moments to return (1-50).", IntBetween<1, 50>>;
  using Length = Description<
      "How long each clip should be (ms), not the whole video: source_in_ms and source_out_ms "
      "are then so far apart, around the moment.",
      std::optional<IntBetween<100, 20'000>>>;
  Length length_ms;
  DefaultVal<Limit> limit = Limit(IntBetween<1, 50>(20));
};

/// The files to look in.
std::vector<const AssetInfo*> chosen_files(const FindHighlightsParams& p,
                                           const PerceptionContext& context) {
  std::vector<const AssetInfo*> files;
  if (const auto& ids = p.asset_ids.value()) {
    for (std::size_t i = 0; i < ids->size(); ++i) {
      const std::string field = "asset_ids." + std::to_string(i);
      const AssetInfo* asset = find_asset(context.assets, (*ids)[i]);
      if (!asset) {
        throw OperationError("find_highlights", "asset_not_found", "no asset " + (*ids)[i], field);
      }
      if (!asset->has_video) {
        throw OperationError("find_highlights", "asset_has_no_video",
                             asset->original_filename + " is audio only", field);
      }
      files.push_back(asset);
    }
    return files;
  }
  for (const AssetInfo& asset : context.assets) {
    if (asset.has_video && !asset.is_still) files.push_back(&asset);
  }
  return files;
}

/// What the shot at this time shows, if that is known.
Generic caption_at(const FootageLayers& layers, Ms at) {
  const ShotsData* shots = layers.shots.available();
  const CaptionsData* captions = layers.captions.available();
  if (!shots || !captions) return {};
  for (std::size_t i = 0; i < std::min(shots->items.size(), captions->captions.size()); ++i) {
    if (at < shots->items[i].start_ms || at >= shots->items[i].end_ms) continue;
    const auto& caption = captions->captions[i];
    return caption ? Generic(*caption) : Generic();
  }
  return {};
}

PerceptionResult find_highlights_tool(const ProjectDocument& document,
                                      const FindHighlightsParams& p, PerceptionContext& context) {
  const auto limit = static_cast<std::size_t>(raw(p.limit));
  std::vector<std::string> not_indexed;
  std::vector<Highlight> all;
  for (const AssetInfo* asset : chosen_files(p, context)) {
    const FootageLayers& layers = layers_of(context.footage, asset->id);
    if (is_pending(layers.motion) || is_pending(layers.loudness)) {
      not_indexed.push_back(asset->original_filename);
      continue;
    }
    std::ranges::move(find_highlights(*asset, layers, raw(p.min_gap_ms), limit),
                      std::back_inserter(all));
  }
  std::ranges::stable_sort(all, std::ranges::greater(), &Highlight::score);
  all.resize(std::min(all.size(), limit));

  if (const auto& length = p.length_ms.value()) {
    for (Highlight& highlight : all) {
      const Ms longest = find_asset(context.assets, highlight.asset_id)->duration_ms;
      const Ms wanted = std::min<Ms>(length->value(), longest);
      highlight.source_in_ms = std::clamp<Ms>(highlight.at_ms - wanted / 2, 0, longest - wanted);
      highlight.source_out_ms = highlight.source_in_ms + wanted;
    }
  }

  Array found;
  for (const Highlight& highlight : all) {
    const AssetInfo& asset = *find_asset(context.assets, highlight.asset_id);
    Array shown;
    for (const FootageMatch::Shown& part : shown_parts(
             document, highlight.asset_id, highlight.source_in_ms, highlight.source_out_ms)) {
      shown.push_back(object(
          {{"track_id", part.track_id}, {"start_ms", part.start_ms}, {"end_ms", part.end_ms}}));
    }
    found.push_back(
        object({{"asset_id", asset.id},
                {"filename", asset.original_filename},
                {"at_ms", highlight.at_ms},
                {"source_in_ms", highlight.source_in_ms},
                {"source_out_ms", highlight.source_out_ms},
                {"score", std::round(100 * highlight.score) / 100},
                {"caption", caption_at(layers_of(context.footage, asset.id), highlight.at_ms)},
                {"on_timeline", shown}}));
  }
  Object data;
  data["highlights"] = Generic(found);
  data["not_indexed_yet"] = Generic(to_array(not_indexed));
  return {Generic(data), {}};
}

}  // namespace

PerceptionTool find_highlights_spec() {
  return tool<FindHighlightsParams>(
      "find_highlights",
      "The most intense moments of the library's videos, best first: where it is loud and much "
      "moves. Also in files that are not on the timeline. at_ms, source_in_ms and source_out_ms "
      "are source times that place_clips and add_clip take. The caption says what the shot shows.",
      find_highlights_tool);
}

}  // namespace editor
