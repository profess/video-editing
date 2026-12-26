// Why a project file can't be read or written, in words for the user.
#pragma once

#include <stdexcept>
#include <string>

namespace editor {

struct ProjectFileError : std::runtime_error {
  enum class Code { cannot_open, in_use, newer_format, not_a_project, write_failed };

  ProjectFileError(Code code, const std::string& message)
      : std::runtime_error(message), code(code) {}

  Code code;
};

}  // namespace editor
