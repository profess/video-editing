// Settings from the environment, with the names in .env.example.
#pragma once

#include <QString>

namespace editor {

/// Empty if it isn't set. A development build (CMake option EDITOR_DEV_ENV) also looks in the
/// repo's .env, because an app started from the Finder gets no shell variables.
QString environment(const char* name);

}  // namespace editor
