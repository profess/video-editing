#include "agent/tools/perception.hpp"

#include "agent/tools/perception_specs.hpp"

namespace editor {

const std::vector<PerceptionTool>& perception_tools() {
  static const std::vector<PerceptionTool> tools = {
      get_transcript_spec(), find_in_transcript_spec(), get_silences_spec(), find_fillers_spec(),
      search_footage_spec(), get_asset_footage_spec(),  view_frames_spec(),  get_clips_spec(),
      get_beats_spec(),      find_highlights_spec(),    list_faces_spec(),
  };
  return tools;
}

}  // namespace editor
