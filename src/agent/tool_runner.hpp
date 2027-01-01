// Runs the tool calls of one agent run on its working document.
#pragma once

#include <rfl.hpp>
#include <string>
#include <vector>

#include "agent/agent_result.hpp"
#include "agent/tools/perception.hpp"
#include "agent/tools/planned_edits.hpp"
#include "model/llm.hpp"

namespace editor {

class ToolRunner {
 public:
  /// `perception` must outlive it.
  ToolRunner(const ProjectDocument& document, EditContext context, PerceptionContext& perception);

  /// Runs one tool call and returns its result for the model. A refused call is a result too.
  rfl::Generic run(const ToolCall& call);

  bool has_images() const { return !images_.empty(); }
  /// This turn's frames, each with its label. Tool messages can't carry images, so they follow
  /// the tool results as a user message.
  Message take_images();

  /// The working document, and what has been done to it so far.
  AgentResult result;

 private:
  rfl::Generic dispatch(const ToolCall& call);
  rfl::Generic look(const PerceptionTool& tool, const std::string& call_id,
                    const rfl::Generic& arguments);
  rfl::Generic edit(const OperationSpec& operation, const rfl::Generic& arguments);
  rfl::Generic planned_edit(const PlannedEditTool& tool, const rfl::Generic& arguments);
  /// Takes an edit over and adds to the answer what the project looks like now.
  rfl::Generic accept(GroupResult edited, rfl::Generic::Object answer);

  EditContext context_;
  PerceptionContext& perception_;
  /// Frames asked for in this turn, and the calls that asked.
  std::vector<FrameImage> images_;
  std::string image_calls_;
};

}  // namespace editor
