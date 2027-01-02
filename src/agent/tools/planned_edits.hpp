// Edits by rule: the model says what it wants ("cut the silences", "add captions"), and the app
// works out the times. The document only gets ordinary operations (plan 15 §4.7, D-034).
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <rfl.hpp>
#include <string>
#include <vector>

#include "document/document.hpp"
#include "footage/footage.hpp"
#include "operations/apply_group.hpp"

namespace editor {

struct PlannedEdit {
  /// In the order in which they are applied. Cuts: the last ones first, so that times and ids of
  /// the later requests stay right.
  std::vector<OperationRequest> requests;
  /// Under this name the answer says what was made; `cut` if `removed_ms` is set.
  std::string made = "captions";
  /// How many ranges, splits, captions or clips. Empty if there is nothing to count.
  std::optional<std::int64_t> count = 0;
  /// Only of cuts.
  std::optional<Ms> removed_ms;
  /// More about what was made. Stands next to the count.
  rfl::Generic::Object details;
  /// Why there is nothing to do, or what is missing. Added to the answer.
  rfl::Generic::Object notes;
};

struct PlannedEditTool {
  std::string name;
  std::string description;
  rfl::Generic params_schema;
  /// Checks the arguments and works out the edit. Throws OperationError as operations do.
  std::function<PlannedEdit(const ProjectDocument&, const rfl::Generic&, const FootageIndexes&,
                            const std::vector<AssetInfo>&)>
      plan;
};

/// `cut_silences`, `cut_fillers`, `split_at_shots`, `make_captions`, `level_clips`, `set_loudness`,
/// `blur_faces` and `follow_face`.
const std::vector<PlannedEditTool>& planned_edit_tools();

}  // namespace editor
