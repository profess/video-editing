// The look of one text, of many, or of a whole track (plan 23 §4.5).
#include <algorithm>
#include <rfl/json.hpp>
#include <unordered_map>

#include "operations/specs.hpp"
#include "operations/support/common.hpp"
#include "operations/support/make_spec.hpp"
#include "operations/support/text_common.hpp"

namespace editor {
namespace {

using rfl::Description;

constexpr const char* kOp = "set_text_style";

struct SetTextStyleParams {
  using Ids = rfl::Validator<std::vector<std::string>,
                             rfl::Size<rfl::AllOf<rfl::Minimum<1>, rfl::Maximum<500>>>>;
  Description<"Ids of the texts. Either this or track_id.", std::optional<Ids>> text_ids;
  Description<"All texts of this overlay track.", std::optional<std::string>> track_id;
  Description<"Fields to set; others stay as they are.", FullStylePatch> style;
};

std::vector<TextItem*> texts_with(ProjectDocument& document, const std::vector<std::string>& ids) {
  std::unordered_map<std::string, std::pair<const Track*, TextItem*>> all;
  for (Track& track : document.tracks) {
    if (auto* items = items_of(track)) {
      for (TextItem& item : *items) all.emplace(item.id, std::pair(&track, &item));
    }
  }
  std::vector<TextItem*> texts;
  for (std::size_t i = 0; i < ids.size(); ++i) {
    const auto found = all.find(ids[i]);
    if (found == all.end()) {
      throw OperationError(kOp, "text_not_found", "no text item with id " + ids[i],
                           "text_ids." + std::to_string(i));
    }
    check_unlocked(kOp, *found->second.first);
    texts.push_back(found->second.second);
  }
  return texts;
}

CreatedIds set_text_style(ProjectDocument& document, const SetTextStyleParams& p,
                          const EditContext&) {
  const auto& ids = p.text_ids.value();
  const auto& track_id = p.track_id.value();
  if (ids.has_value() == track_id.has_value()) {
    throw OperationError(kOp, "params_invalid", "give either text_ids or track_id", "text_ids");
  }
  const FullStylePatch& patch = p.style.value();
  if (patch.empty()) {
    throw OperationError(kOp, "nothing_to_change", "give at least one field to change", "style");
  }
  patch.check(kOp);
  std::vector<TextItem*> texts;
  if (ids) {
    texts = texts_with(document, ids->value());
  } else {
    Track& track = overlay_track_for(document, kOp, track_id);
    check_unlocked(kOp, track);
    for (TextItem& item : *items_of(track)) texts.push_back(&item);
    if (texts.empty()) {
      throw OperationError(kOp, "nothing_to_change", "this track has no texts", "track_id");
    }
  }
  for (TextItem* item : texts) patch.apply_to(item->style.value());
  return {};
}

}  // namespace

OperationSpec set_text_style_spec() {
  return edit_spec<SetTextStyleParams>(
      kOp,
      "Change how texts look and move: font, colours, outline, shadow, box, place, rotation, how "
      "they appear. For several texts at once, or all of a track, such as the caption track.",
      set_text_style);
}

}  // namespace editor
