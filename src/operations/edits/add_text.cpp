#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"
#include "operations/support/text_common.hpp"

namespace editor {
namespace {

using rfl::DefaultVal;
using rfl::Description;

struct AddTextParams {
  Description<"The text to show (at most 200 characters, 3 lines).", std::string> text;
  Description<"When the text appears (ms).", Ms> timeline_start_ms;
  Description<"How long the text is shown (ms).", Ms> duration_ms;
  DefaultVal<Description<"Optional styling.", TextStylePatch>> style;
  Description<"Overlay track to add it to. Omit for the topmost one.", std::optional<std::string>>
      track_id;
};

CreatedIds add_text(ProjectDocument& document, const AddTextParams& p, const EditContext& context) {
  const std::string op = "add_text";
  Track& track = overlay_track_for(document, op, p.track_id.value());
  check_not_captions(op, track);
  check_unlocked(op, track);
  check_text(op, p.text.value());
  check_not_negative(op, p.timeline_start_ms.value(), "timeline_start_ms");
  check_min_duration(document, op, p.duration_ms.value(), "duration_ms");
  TextItem item;
  item.id = context.new_id();
  item.text = p.text.value();
  item.timeline_start_ms = p.timeline_start_ms.value();
  item.duration_ms = p.duration_ms.value();
  p.style.value().value().apply_to(item.style.value());
  CreatedIds created = {item.id};
  items_of(track)->push_back(std::move(item));
  return created;
}

}  // namespace

OperationSpec add_text_spec() {
  return edit_spec<AddTextParams>(
      "add_text",
      "Add a text overlay (title or caption) shown from timeline_start_ms for duration_ms. Text "
      "may overlap other text and may extend past the end of the video. Returns its id.",
      add_text);
}

}  // namespace editor
