// Whether pictures come in time when a file plays backwards or in a loop (plan 27 §4.7). Without a
// window or sound: it only decodes, by the clock.
#pragma once

#include <filesystem>
#include <string>

namespace editor {

/// Plays 10 s backwards, then 5 rounds of 2 s. JSON with the pictures that were missing when their
/// time came. Throws MediaError.
std::string measure_backwards(const std::filesystem::path& file);

}  // namespace editor
