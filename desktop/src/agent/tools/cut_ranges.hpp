// What can be cut on a track: shared by the tools that list it and those that cut it. Included
// only by them, as perception_common.hpp.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "agent/tools/perception_common.hpp"

namespace editor {

/// An optional part of the timeline.
using OptionalStart =
    rfl::Description<"Timeline start (ms). Default: start of the timeline.", std::optional<Time>>;
using OptionalEnd =
    rfl::Description<"Timeline end (ms). Default: end of the timeline.", std::optional<Time>>;

/// Refuses an end that isn't after the start.
void check_part(const std::string& op, const OptionalStart& start, const OptionalEnd& end);

/// The silences of at least `shortest`, limited to the part.
std::vector<Silence> silences_in(const TimelineFootage& footage, const OptionalStart& start,
                                 const OptionalEnd& end, Ms shortest);
/// The filler words whose middle is in the part.
std::vector<Word> fillers_in(const TimelineFootage& footage, const OptionalStart& start,
                             const OptionalEnd& end);

/// Adds to an answer why there are no silences or fillers, or that some may be missing.
void note_silences(const TimelineFootage& footage, bool none, Ms shortest,
                   rfl::Generic::Object& data);
void note_transcript(const TimelineFootage& footage, rfl::Generic::Object& data);

}  // namespace editor
