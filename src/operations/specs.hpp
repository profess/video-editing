// One function per operation, defined in the module named after it. The registry lists them.
#pragma once

#include "operations/operation.hpp"

namespace editor {

OperationSpec add_captions_spec();
OperationSpec add_clip_spec();
OperationSpec find_texts_spec();
OperationSpec add_shape_spec();
OperationSpec add_text_spec();
OperationSpec add_track_spec();
OperationSpec close_gaps_spec();
OperationSpec copy_items_spec();
OperationSpec copy_properties_spec();
OperationSpec delete_clip_spec();
OperationSpec delete_shape_spec();
OperationSpec resize_project_spec();
OperationSpec delete_text_spec();
OperationSpec delete_track_spec();
OperationSpec get_media_info_spec();
OperationSpec get_project_spec();
OperationSpec join_clips_spec();
OperationSpec list_assets_spec();
OperationSpec move_clip_spec();
OperationSpec join_texts_spec();
OperationSpec move_track_spec();
OperationSpec place_clips_spec();
OperationSpec remove_ranges_spec();
OperationSpec replace_clip_spec();
OperationSpec replace_in_texts_spec();
OperationSpec roll_slip_slide_spec();
OperationSpec set_clip_properties_spec();
OperationSpec set_effects_spec();
OperationSpec set_processing_spec();
OperationSpec set_text_style_spec();
OperationSpec set_transition_spec();
OperationSpec set_keyframes_spec();
OperationSpec set_master_volume_spec();
OperationSpec set_sound_effects_spec();
OperationSpec set_mask_spec();
OperationSpec split_clip_spec();
OperationSpec split_text_spec();
OperationSpec trim_clip_spec();
OperationSpec retime_clip_spec();
OperationSpec update_shape_spec();
OperationSpec update_text_spec();
OperationSpec update_track_spec();

}  // namespace editor
