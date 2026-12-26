// New ids for clips, texts, tracks, media and projects.
#pragma once

#include <string>

namespace editor {

/// A random id in the form the web app uses (UUID version 4).
std::string new_uuid();

}  // namespace editor
