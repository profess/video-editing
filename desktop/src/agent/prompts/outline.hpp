// The footage of a long timeline in one line per section, for the system prompt (plan 15 §4.7).
//
//   [00:00.000 = 0 → 02:00.000 = 120000] SAID (285 words): "So today we're going to look at…"
//   SHOWN at 20000-30000: "a person at a desk talks to the camera" 6 silences, 5400 ms
#pragma once

#include <string>

#include "footage/footage.hpp"

namespace editor {

/// How long a section is, so that there are at most 50 of them.
Ms section_length(Ms duration_ms);

/// The timeline's footage in at most about `kFootageLogBudget` characters.
std::string footage_outline(const TimelineFootage& footage, Ms duration_ms);

}  // namespace editor
