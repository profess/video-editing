// How loud parts of files and the whole timeline are, worked out from the loudness layer (plan 25
// §4.6), as ITU-R BS.1770 says: blocks of 400 ms, without those that are much quieter.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "footage/footage.hpp"

namespace editor {

/// Loudness of a part of a file, in tenths of LUFS; null if there is nothing above -70.
std::optional<int> loudness_of(const LoudnessData& data, Ms source_in, Ms source_out);

/// Estimate for the whole timeline with volumes and fades, without effects, ducking and limiter.
std::optional<int> mix_loudness(const ProjectDocument& document, const FootageIndexes& indexes);

/// Whether any of the clip's sound reaches the mix, as far as the document says.
bool is_heard(const Track& track, const Clip& clip);

/// The files of heard clips whose loudness isn't known, by name.
std::vector<std::string> without_loudness(const ProjectDocument& document,
                                          const FootageIndexes& indexes);

}  // namespace editor
