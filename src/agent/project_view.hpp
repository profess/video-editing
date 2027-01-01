// The project as the model sees it: whole, as an outline if it has many clips, or only what an
// edit changed (plan 15 §4.7).
#pragma once

#include <cstddef>
#include <rfl.hpp>
#include <string>
#include <utility>
#include <vector>

#include "document/document.hpp"
#include "document/timeline.hpp"

namespace editor {

/// Projects with more clips, texts and shapes than this are never sent whole.
inline constexpr std::size_t kMaxListedItems = 60;

/// Whether the project has more than `kMaxListedItems` clips, texts and shapes.
bool is_large(const ProjectDocument& document);

/// What `get_project` answers: for a large project, an outline without its items.
rfl::Generic project_view(const ProjectDocument& document);

/// What an edit changed.
rfl::Generic changes_view(const ProjectDocument& before, const ProjectDocument& after);

struct ViewedItem {
  std::string id;
  ItemKind kind = ItemKind::clip;
  /// As in the `clips`, `texts` or `shapes` of the project.
  rfl::Generic::Object fields;
};
/// All clips, texts and shapes, in timeline order.
std::vector<ViewedItem> items_view(const ProjectDocument& document);

}  // namespace editor
