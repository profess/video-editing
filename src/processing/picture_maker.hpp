// Makes the picture of a clip anew: deinterlaced, without noise, calm, with more pictures, in this
// order, as its recipe says (plan 29 §4.6 and §4.7).
#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>

#include "document/processing.hpp"

namespace editor {

/// Writes the range of `original` to `output`, upright and with its own times. Returns the
/// original's time of the first picture, or nothing if `on_progress`, which gets 0 to 1, said to
/// stop. Throws MediaError.
std::optional<Ms> make_picture(const std::filesystem::path& original, const std::string& recipe,
                               MadeRange range, const std::filesystem::path& output,
                               const std::function<bool(double)>& on_progress);

}  // namespace editor
