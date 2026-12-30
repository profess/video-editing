// Taking a range of time out of a track.
#pragma once

#include "operations/operation.hpp"

namespace editor {

/// Removes [start, end) from one video or audio track without moving anything. A piece shorter
/// than a frame goes too. Only a clip split in two needs a new id, for its right piece; it is added
/// to `created`.
void cut_range(const ProjectDocument& document, Track& track, Ms start, Ms end,
               const EditContext& context, CreatedIds& created);

}  // namespace editor
