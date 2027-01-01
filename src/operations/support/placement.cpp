#include "operations/support/placement.hpp"

#include "operations/support/common.hpp"

namespace editor {

const AssetInfo& usable_asset(const std::string& op, const Track& track,
                              const std::string& asset_id, const EditContext& context,
                              const std::string& path) {
  const AssetInfo* asset = find_asset(context.assets, asset_id);
  if (!asset) {
    throw OperationError(op, "asset_not_found", "no asset with id " + asset_id, path + "asset_id");
  }
  if (is_audio(track) && !asset->has_audio) {
    throw OperationError(op, "asset_has_no_audio", "this asset has no audio for an audio track",
                         path + "asset_id");
  }
  if (is_video(track) && !asset->has_video) {
    throw OperationError(op, "asset_has_no_video",
                         "this asset is audio only; place it on an audio track", path + "asset_id");
  }
  return *asset;
}

void check_source_range(const std::string& op, const AssetInfo& asset, Ms in, Ms out,
                        const std::string& field) {
  const SourceLimits limits = source_limits(asset);
  if (limits.least <= in && in < out && out <= limits.most) return;
  throw OperationError(op, "source_range_invalid",
                       asset.is_still ? "source_in_ms must be before source_out_ms"
                                      : "source range must satisfy 0 <= in < out <= " +
                                            std::to_string(asset.duration_ms) + " ms",
                       field);
}

Clip new_clip(const ProjectDocument& document, const std::string& op, const Track& track,
              const SourceRange& range, const EditContext& context, const std::string& path) {
  const AssetInfo* asset = &usable_asset(op, track, range.asset_id, context, path);
  Clip clip{.asset_id = asset->id,
            .source_in_ms = range.in_ms,
            .source_out_ms = range.out_ms.value_or(asset->is_still ? range.in_ms + kStillLengthMs
                                                                   : asset->duration_ms)};
  check_source_range(op, *asset, clip.source_in_ms, clip.source_out_ms, path + "source_in_ms");
  check_min_duration(document, op, duration_ms(clip), path + "source_out_ms");
  return clip;
}

void check_one_way(const std::string& op, bool make_room, bool overwrite) {
  if (!make_room || !overwrite) return;
  throw OperationError(op, "params_invalid", "give make_room or overwrite, not both", "overwrite");
}

Ms make_room(ProjectDocument& document, const std::string& op, const Track& track, Ms drop,
             Ms duration, const Clip* lifted, const std::optional<std::string>& excluded_track) {
  check_not_negative(op, drop, "timeline_start_ms");
  const std::vector<std::string> edited = {track_id(track)};

  std::optional<Ms> insert_at;
  std::optional<Ms> next_start;
  for (const Clip& clip : *clips_of(track)) {
    const Ms start = clip.timeline_start_ms;
    const Ms end = end_ms(clip);
    if (!insert_at && start <= drop && drop < end) {
      insert_at = drop - start <= end - drop ? start : end;
    }
    if (start >= drop && (!next_start || start < *next_start)) next_start = start;
  }

  if (insert_at) {
    Ms at = *insert_at;
    if (lifted) {
      const Ms old_end = end_ms(*lifted);
      ripple(document, op, edited, old_end, -duration_ms(*lifted));
      if (at >= old_end) at -= duration_ms(*lifted);
    }
    ripple(document, op, edited, at, duration, excluded_track);
    return at;
  }
  if (next_start && drop + duration > *next_start) {
    ripple(document, op, edited, *next_start, drop + duration - *next_start, excluded_track);
  }
  return drop;
}

}  // namespace editor
