#include "agent/tools/planned_edits.hpp"

#include "agent/tools/bulk_cuts.hpp"
#include "agent/tools/caption_tools.hpp"
#include "agent/tools/face_tools.hpp"
#include "agent/tools/loudness_tools.hpp"

namespace editor {

const std::vector<PlannedEditTool>& planned_edit_tools() {
  static const std::vector<PlannedEditTool> tools = [] {
    std::vector<PlannedEditTool> all = bulk_cut_tools();
    all.push_back(make_captions_tool());
    all.push_back(level_clips_tool());
    all.push_back(set_loudness_tool());
    all.push_back(blur_faces_tool());
    all.push_back(follow_face_tool());
    return all;
  }();
  return tools;
}

}  // namespace editor
