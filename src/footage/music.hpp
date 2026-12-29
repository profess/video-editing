// The beats of a song's file with how loud it is there, and where it gets much louder
// (plan 10 §4.2). All times are source ms.
#pragma once

#include <optional>
#include <vector>

#include "footage/footage.hpp"

namespace editor {

/// The mean from 1.5 s before to 1.5 s after, in tenths of LUFS, as far as the file goes.
std::optional<double> loudness_around(const LoudnessData& loudness, Ms at_ms);

/// How much louder the 3 s after are than the 3 s before, in tenths of LU. Null without 3 s of
/// sound on both sides.
std::optional<double> rise_at(const LoudnessData& loudness, Ms at_ms);

}  // namespace editor
