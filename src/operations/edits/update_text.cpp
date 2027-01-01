#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"
#include "operations/support/text_common.hpp"

namespace editor {
namespace {

using rfl::Description;

struct UpdateTextParams {
  Description<"Id of the text item to change.", std::string> text_id;
  Description<"New text.", std::optional<std::string>> text;
  Description<"New start time (ms).", std::optional<Ms>> timeline_start_ms;
  Description<"New duration (ms).", std::optional<Ms>> duration_ms;
  Description<"Destination overlay track.", std::optional<std::string>> track_id;
  using Patch =
      Description<"Style fields to set; omitted fields keep their current (or default) value.",
                  TextStylePatch>;
  Description<"Style fields to change.", std::optional<Patch>> style;
};

CreatedIds update_text(ProjectDocument& document, const UpdateTextParams& p, const EditContext&) {
  const std::string op = "update_text";
  auto [source, found] = find_text(document, op, p.text_id.value());
  check_unlocked(op, source);
  const auto& style = p.style.value();
  if (!p.text.value() && !p.timeline_start_ms.value() && !p.duration_ms.value() &&
      !p.track_id.value() && (!style || style->value().empty())) {
    throw OperationError(op, "nothing_to_change", "give at least one field to change");
  }

  const TextItem before = found;
  TextItem* item = &found;
  if (const auto& destination = p.track_id.value();
      destination && *destination != track_id(source)) {
    Track& target = require_track(document, op, *destination);
    if (!is_overlay(target)) {
      throw OperationError(op, "track_kind_mismatch", "destination must be an overlay track",
                           "track_id");
    }
    check_not_captions(op, source);
    check_not_captions(op, target);
    check_unlocked(op, target);
    items_of(target)->push_back(take(*items_of(source), p.text_id.value()));
    item = &items_of(target)->back();
  }
  if (const auto& text = p.text.value()) {
    check_text(op, *text);
    item->text = *text;
  }
  if (const auto& start = p.timeline_start_ms.value()) {
    check_not_negative(op, *start, "timeline_start_ms");
    item->timeline_start_ms = *start;
  }
  if (const auto& duration = p.duration_ms.value()) {
    check_min_duration(document, op, *duration, "duration_ms");
    item->duration_ms = *duration;
  }
  fit_words(*item, before);
  if (style) style->value().apply_to(item->style.value());
  return {};
}

}  // namespace

OperationSpec update_text_spec() {
  return edit_spec<UpdateTextParams>(
      "update_text",
      "Change a text overlay. Only the given fields change; style fields are merged into the "
      "existing style.",
      update_text);
}

}  // namespace editor
