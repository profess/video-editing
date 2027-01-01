// Read-only tools for the agent: they return data and never change the document.
#include <algorithm>
#include <cmath>

#include "document/notation.hpp"
#include "operations/specs.hpp"
#include "operations/support/make_spec.hpp"
#include "operations/support/properties_view.hpp"

namespace editor {
namespace {

struct AssetView {
  std::string asset_id;
  std::string filename;
  /// Only for a picture, which has none of the other optional fields.
  std::optional<std::string> kind;
  std::optional<Ms> duration_ms;
  int width;
  int height;
  std::optional<double> fps;
  std::optional<bool> has_audio;
  std::optional<bool> has_video;
  std::optional<std::string> note;
};

AssetView asset_view(const AssetInfo& asset) {
  if (asset.is_still) {
    return {.asset_id = asset.id,
            .filename = asset.original_filename,
            .kind = "picture",
            .width = asset.width,
            .height = asset.height};
  }
  const double fps = asset.fps_den ? static_cast<double>(asset.fps_num) / asset.fps_den : 0.0;
  return {.asset_id = asset.id,
          .filename = asset.original_filename,
          .duration_ms = asset.duration_ms,
          .width = asset.width,
          .height = asset.height,
          .fps = std::round(fps * 1000) / 1000,
          .has_audio = asset.has_audio,
          .has_video = asset.has_video};
}

struct ClipView {
  std::string clip_id;
  std::string track_id;
  std::string asset_id;
  Ms timeline_start_ms;
  Ms timeline_end_ms;
  Ms source_in_ms;
  Ms source_out_ms;
  /// Only what is set.
  std::optional<rfl::Generic::Object> properties;
};

struct TextView {
  std::string text_id;
  std::string track_id;
  std::string text;
  Ms timeline_start_ms;
  Ms timeline_end_ms;
  TextStyle style;
  /// Only what is set.
  std::optional<rfl::Generic::Object> properties;
};

struct ShapeView {
  std::string shape_id;
  std::string track_id;
  std::string shape;
  Ms timeline_start_ms;
  Ms timeline_end_ms;
  /// Only what is set.
  ShapeStyle style;
  std::optional<rfl::Generic::Object> properties;
};

struct ProjectView {
  ProjectSettings settings;
  /// Only if it is set.
  std::optional<ProjectSound> sound;
  Ms duration_ms;
  std::string timeline;
  std::vector<rfl::Generic> tracks;
  std::vector<ClipView> clips;
  std::vector<TextView> texts;
  std::optional<std::vector<ShapeView>> shapes;
};

/// The captions of a track in a few numbers: there can be thousands. `find_texts` lists them.
void add_captions(const std::vector<TextItem>& items, rfl::Generic::Object& view) {
  view["count"] = rfl::Generic(static_cast<std::int64_t>(items.size()));
  if (items.empty()) return;
  Ms end = 0;
  for (const TextItem& item : items) end = std::max(end, end_ms(item));
  view["start_ms"] = rfl::Generic(items.front().timeline_start_ms);
  view["end_ms"] = rfl::Generic(end);
  view["style"] = rfl::to_generic(items.front().style.value());
}

/// A track's own fields, without its content, and whether it is the main track.
rfl::Generic track_view(const Track& track, bool main) {
  const auto fields =
      track.visit([](const auto& t) { return rfl::to_generic(t); }).to_object().value();
  rfl::Generic::Object view;
  for (const auto& [name, value] : fields) {
    if (name == "clips" || name == "items" || name == "shapes" || name == "kind") continue;
    view.insert(name, value);
    // Where the web app has it: the model gets the same text it was evaluated with.
    if (name == "sync_lock") view["kind"] = rfl::Generic(track_kind(track));
  }
  view["main"] = rfl::Generic(main);
  if (is_caption_track(track)) add_captions(*items_of(track), view);
  return view;
}

struct GetProjectParams {};

/// Every track and item with exact ids and millisecond positions.
rfl::Generic get_project(const ProjectDocument& document, const GetProjectParams&,
                         const EditContext&) {
  ProjectView view{.settings = document.settings,
                   .sound = document.sound.value(),
                   .duration_ms = duration_ms(document),
                   .timeline = format_timeline(document)};
  const Track* main = &main_track(document);
  const Ms min_ms = min_duration_ms(document);
  for (const Track& track : document.tracks) {
    view.tracks.push_back(track_view(track, &track == main));
    if (const auto* clips = clips_of(track)) {
      for (std::size_t i = 0; i < clips->size(); ++i) {
        const Clip& clip = (*clips)[i];
        view.clips.push_back({clip.id, track_id(track), clip.asset_id, clip.timeline_start_ms,
                              end_ms(clip), clip.source_in_ms, clip.source_out_ms,
                              properties_view(clip, active_transition(*clips, i, min_ms))});
      }
    } else if (!is_caption_track(track)) {
      for (const TextItem& item : *items_of(track)) {
        view.texts.push_back({item.id, track_id(track), item.text, item.timeline_start_ms,
                              end_ms(item), item.style.value(), properties_view(item)});
      }
      for (const ShapeItem& shape : shapes_of(track)) {
        if (!view.shapes) view.shapes.emplace();
        view.shapes->push_back({shape.id, track_id(track), shape.shape.name(),
                                shape.timeline_start_ms, end_ms(shape), shape.style,
                                properties_view(shape)});
      }
    }
  }
  return rfl::to_generic(view);
}

struct GetMediaInfoParams {
  rfl::Description<"Id of the asset.", std::string> asset_id;
};

rfl::Generic get_media_info(const ProjectDocument&, const GetMediaInfoParams& p,
                            const EditContext& context) {
  const AssetInfo* asset = find_asset(context.assets, p.asset_id.value());
  if (!asset) {
    throw OperationError("get_media_info", "asset_not_found", "no asset " + p.asset_id.value(),
                         "asset_id");
  }
  AssetView view = asset_view(*asset);
  if (asset->is_still) {
    view.note = "A picture has no start or end: source times may be below 0 or as large as needed.";
  }
  return rfl::to_generic(view);
}

struct ListAssetsParams {};

rfl::Generic list_assets(const ProjectDocument&, const ListAssetsParams&,
                         const EditContext& context) {
  std::vector<AssetView> views;
  views.reserve(context.assets.size());
  for (const AssetInfo& asset : context.assets) views.push_back(asset_view(asset));
  return rfl::to_generic(views);
}

}  // namespace

OperationSpec get_project_spec() {
  return read_spec<GetProjectParams>(
      "get_project",
      "Return the current project: settings, duration, and every clip, text and shape with ids and "
      "times in ms.",
      get_project);
}

OperationSpec get_media_info_spec() {
  return read_spec<GetMediaInfoParams>(
      "get_media_info",
      "Return an asset's duration, resolution, frame rate, and whether it has audio.",
      get_media_info);
}

OperationSpec list_assets_spec() {
  return read_spec<ListAssetsParams>(
      "list_assets", "List every uploaded asset in the project's media library.", list_assets);
}

}  // namespace editor
