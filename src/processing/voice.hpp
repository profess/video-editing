// Takes the voice out of a sound, with the audio unit of macOS (plan 29 §4.5).
#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>

#include "document/processing.hpp"

namespace editor {

/// Writes the range of `original` to `output`, with as many samples as it has. The recipe is
/// "voice=<percent>". Both channels become the same. Returns the original's time of the first
/// sample, or nothing if `on_progress`, which gets 0 to 1, said to stop. Throws MediaError.
std::optional<Ms> make_sound(const std::filesystem::path& original, const std::string& recipe,
                             MadeRange range, const std::filesystem::path& output,
                             const std::function<bool(double)>& on_progress);

}  // namespace editor
