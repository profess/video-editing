#include "operations/support/person_mask.hpp"

#include <algorithm>

#include "document/effects.hpp"
#include "document/masks.hpp"

namespace editor {

void check_person(const std::string& op, const std::string& field, const Clip& clip,
                  const EditContext& context) {
  const AssetInfo* asset = find_asset(context.assets, clip.asset_id);
  if (!asset || !asset->is_still) return;
  const auto with_person = [](const std::optional<Mask>& mask) {
    return mask && has_person(*mask);
  };
  if (!with_person(clip.mask.value()) &&
      std::ranges::none_of(effects_of(clip), [&](const Effect& effect) {
        return with_person(effect.mask.value());
      })) {
    return;
  }
  throw OperationError(op, "property_not_applicable",
                       clip.id +
                           " would be a photo with a person mask; remove the mask with set_mask "
                           "first",
                       field);
}

}  // namespace editor
