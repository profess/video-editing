// The perception tools, one function each. Only for the registry in perception.cpp.
#pragma once

#include "agent/tools/perception.hpp"

namespace editor {

PerceptionTool get_transcript_spec();
PerceptionTool find_in_transcript_spec();
PerceptionTool get_silences_spec();
PerceptionTool find_fillers_spec();
PerceptionTool search_footage_spec();
PerceptionTool get_asset_footage_spec();
PerceptionTool view_frames_spec();
PerceptionTool get_clips_spec();
PerceptionTool get_beats_spec();
PerceptionTool find_highlights_spec();
PerceptionTool list_faces_spec();

}  // namespace editor
