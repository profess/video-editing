#include "agent/tools/planned_edits.hpp"

#include "agent/tools/bulk_cuts.hpp"
#include "agent/tools/caption_tools.hpp"

namespace editor {

const std::vector<PlannedEditTool>& planned_edit_tools() {
  static const std::vector<PlannedEditTool> tools = [] {
    std::vector<PlannedEditTool> all = bulk_cut_tools();
    all.push_back(make_captions_tool());
    return all;
  }();
  return tools;
}

}  // namespace editor
