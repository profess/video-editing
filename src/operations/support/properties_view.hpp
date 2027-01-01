// What the agent sees of a clip beyond its times.
#pragma once

#include <optional>
#include <rfl.hpp>

#include "document/transitions.hpp"

namespace editor {

/// Only what is set, under the names that `set_clip_properties` takes. Null if nothing is. It
/// shows what plays: a fade that doesn't fit the clip appears as short as it is heard, and a
/// transition only while it is active.
std::optional<rfl::Generic::Object> properties_view(
    const Clip& clip, const std::optional<ActiveTransition>& transition);
std::optional<rfl::Generic::Object> properties_view(const TextItem& item);
/// Only the animations: its style is shown whole.
std::optional<rfl::Generic::Object> properties_view(const ShapeItem& item);

}  // namespace editor
