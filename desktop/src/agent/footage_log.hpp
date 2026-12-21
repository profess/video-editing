// The footage log: the timeline's index as compact text for the system prompt.
//
//   [00:12.340 = 12340 → 00:15.900 = 15900] SHOT: a person at a desk talks to the camera
//   [00:12.400 = 12400 → 00:14.100 = 14100] SAID: "So today we're going to"
//   [00:14.100 = 14100 → 00:14.900 = 14900] SILENCE
#pragma once

#include <cstddef>
#include <string>

#include "footage/footage.hpp"

namespace editor {

inline constexpr std::size_t kFootageLogBudget = 12'000;

/// Shots, speech and silences in at most about `budget` characters: speech is dropped first (the
/// transcript tools have it), then the log is cut short with a note.
std::string format_footage_log(const TimelineFootage& footage,
                               std::size_t budget = kFootageLogBudget);

}  // namespace editor
