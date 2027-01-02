#include "operations/support/steady.hpp"

#include "document/masks.hpp"
#include "document/processing.hpp"

namespace editor {

void check_steady(const std::string& op, const std::string& field,
                  const std::vector<Target>& clips) {
  std::string names;
  std::size_t count = 0;
  for (const Target& target : clips) {
    if (stabilise_percent(*target.clip) == 0 || !has_moving_mask(*target.clip)) continue;
    names += (names.empty() ? "" : ", ") + target.clip->id;
    ++count;
  }
  if (count == 0) return;
  const bool one = count == 1;
  std::string message;
  if (op == "set_processing") {
    message = names + (one ? " has a mask that moves" : " have masks that move") + "; remove " +
              (one ? "it" : "them") + " first (blurred faces: blur_faces with remove), or leave " +
              (one ? "this clip" : "these clips") + " out";
  } else if (op == "set_mask") {
    message = names + (one ? " is" : " are") + " stabilised; set stabilise_percent to 0 first";
  } else {
    message = names + " would be stabilised and have a mask that moves";
  }
  throw OperationError(op, "mask_moves_when_stabilised", message, field);
}

}  // namespace editor
