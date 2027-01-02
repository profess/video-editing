#include "operations/registry.hpp"

#include <algorithm>

#include "document/invariants.hpp"
#include "operations/specs.hpp"

namespace editor {
namespace {

const OperationSpec& find_spec(std::string_view name) {
  const auto& all = operations();
  const auto found = std::find_if(all.begin(), all.end(),
                                  [&](const OperationSpec& spec) { return spec.name == name; });
  if (found == all.end()) {
    throw OperationError(std::string(name), "unknown_operation",
                         "unknown operation '" + std::string(name) + "'");
  }
  return *found;
}

}  // namespace

const std::vector<OperationSpec>& operations() {
  static const std::vector<OperationSpec> all = {
      add_clip_spec(),          add_text_spec(),          delete_clip_spec(),
      delete_text_spec(),       add_track_spec(),         delete_track_spec(),
      update_track_spec(),      move_track_spec(),        move_clip_spec(),
      get_project_spec(),       get_media_info_spec(),    list_assets_spec(),
      remove_ranges_spec(),     split_clip_spec(),        trim_clip_spec(),
      retime_clip_spec(),       update_text_spec(),       set_clip_properties_spec(),
      place_clips_spec(),       set_transition_spec(),    set_keyframes_spec(),
      set_effects_spec(),       set_mask_spec(),          roll_slip_slide_spec(),
      copy_items_spec(),        replace_clip_spec(),      close_gaps_spec(),
      join_clips_spec(),        copy_properties_spec(),   add_captions_spec(),
      set_text_style_spec(),    split_text_spec(),        join_texts_spec(),
      replace_in_texts_spec(),  find_texts_spec(),        add_shape_spec(),
      update_shape_spec(),      delete_shape_spec(),      resize_project_spec(),
      set_sound_effects_spec(), set_master_volume_spec(), set_processing_spec(),
  };
  return all;
}

OperationResult apply_operation(const ProjectDocument& document, std::string_view name,
                                const rfl::Generic& params, const EditContext& context) {
  const OperationSpec& spec = find_spec(name);
  if (!spec.edit) {
    throw OperationError(spec.name, "not_an_edit", spec.name + " is read-only and cannot edit");
  }
  OperationResult result{document, {}};
  result.created_ids = spec.edit(result.document, params, context);
  sort_items(result.document);
  validate_document(result.document, context.assets);
  return result;
}

rfl::Generic run_read_tool(const ProjectDocument& document, std::string_view name,
                           const rfl::Generic& params, const EditContext& context) {
  const OperationSpec& spec = find_spec(name);
  if (!spec.read) {
    throw OperationError(spec.name, "not_read_only",
                         spec.name + " is an edit, not a read-only tool");
  }
  return spec.read(document, params, context);
}

}  // namespace editor
