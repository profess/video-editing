// Reading and writing the project document as JSON.
#pragma once

#include <string>
#include <string_view>

#include "document/document.hpp"

namespace editor {

/// Reads a v2 document. Missing optional fields get their defaults, unknown fields are
/// ignored, and anything invalid is an error.
rfl::Result<ProjectDocument> parse_document(std::string_view json);

/// Writes every field, defaults included, as the web API does.
std::string write_document(const ProjectDocument& document);

/// The JSON Schema generated from the structs (snapshot: schemas/document.schema.json).
std::string document_schema();

}  // namespace editor
