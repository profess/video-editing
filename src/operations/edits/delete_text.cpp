#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"

namespace editor {
namespace {

struct DeleteTextParams {
  rfl::Description<"Id of the text item to delete.", std::string> text_id;
};

CreatedIds delete_text(ProjectDocument& document, const DeleteTextParams& p, const EditContext&) {
  const std::string op = "delete_text";
  Track& track = find_text(document, op, p.text_id.value()).track;
  check_unlocked(op, track);
  take(*items_of(track), p.text_id.value());
  return {};
}

}  // namespace

OperationSpec delete_text_spec() {
  return edit_spec<DeleteTextParams>("delete_text", "Remove a text overlay.", delete_text);
}

}  // namespace editor
