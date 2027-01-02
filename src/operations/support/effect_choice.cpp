#include "operations/support/effect_choice.hpp"

#include <vector>

#include "document/effects.hpp"
#include "document/masks.hpp"
#include "operations/operation.hpp"

namespace editor {

std::size_t find_effect(const std::string& op, const Clip& clip, const std::string& type,
                        const std::optional<int>& index) {
  const std::vector<Effect>& effects = effects_of(clip);
  std::string all;
  std::string same;
  std::vector<std::size_t> found;
  for (std::size_t i = 0; i < effects.size(); ++i) {
    const std::string name = effects[i].type.name();
    const std::string made_by = is_searched(effects[i]) ? " (made by blur_faces)" : "";
    const std::string entry = name + " at " + std::to_string(i) + made_by;
    all += (all.empty() ? "" : ", ") + entry;
    if (name != type) continue;
    same += (same.empty() ? "" : ", ") + entry;
    found.push_back(i);
  }
  const std::string has = all.empty() ? "it has no effects" : "it has " + all;
  if (index) {
    const auto i = static_cast<std::size_t>(*index);
    if (i < effects.size() && effects[i].type.name() == type) return i;
    throw OperationError(
        op, "effect_not_found",
        "clip " + clip.id + " has no " + type + " at " + std::to_string(*index) + "; " + has,
        "effect_index");
  }
  if (found.empty()) {
    throw OperationError(op, "effect_not_found", "clip " + clip.id + " has no " + type + "; " + has,
                         "effect");
  }
  if (found.size() > 1) {
    throw OperationError(op, "effect_ambiguous",
                         "clip " + clip.id + " has " + same + "; say which with effect_index",
                         "effect_index");
  }
  return found.front();
}

}  // namespace editor
