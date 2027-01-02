#include "agent/tools/tools.hpp"

#include "agent/tools/perception.hpp"
#include "agent/tools/planned_edits.hpp"
#include "document/generic.hpp"
#include "operations/registry.hpp"

namespace editor {
namespace {

using rfl::Generic;

const Generic::Object* as_object(const Generic& value) {
  return std::get_if<Generic::Object>(&value.variant());
}

/// A schema as the model gets it. An optional field is `anyOf: [T, null]` in our schemas, and some
/// servers drop `anyOf` before the model sees it, with the type, limits and allowed values. So it
/// gets T; that the field isn't `required` says the rest. Null is still accepted.
Generic for_model(const Generic& schema) {
  if (const auto* array = std::get_if<Generic::Array>(&schema.variant())) {
    Generic::Array out;
    for (const Generic& item : *array) out.push_back(for_model(item));
    return Generic(out);
  }
  const Generic::Object* fields = as_object(schema);
  if (!fields) return schema;
  const bool optional = fields->count("anyOf") > 0;
  Generic::Object out;
  for (const auto& [key, value] : *fields) {
    if (key == "anyOf") {
      const Generic given = for_model(std::get<Generic::Array>(value.variant()).front());
      for (const auto& [name, part] : *as_object(given)) {
        if (fields->count(name) == 0) out.insert(name, part);
      }
    } else if (!optional || key != "default") {
      out.insert(key, for_model(value));
    }
  }
  return Generic(out);
}

/// The tools are sent with every call, so the long lists of looks are described only once.
Generic with_style_as_in(const Generic& schema, const std::string& description) {
  Generic::Object out = *as_object(schema);
  Generic::Object properties = *as_object(out.at("properties"));
  properties["style"] = object({{"type", "object"}, {"description", description}});
  out["properties"] = Generic(properties);
  return Generic(out);
}

/// Without a field that only the app's own planned edits give.
Generic without(const Generic& schema, const std::string& property, const std::string& field) {
  Generic::Object out = *as_object(schema);
  Generic::Object properties = *as_object(out.at("properties"));
  Generic::Object inner = *as_object(properties.at(property));
  Generic::Object fields;
  for (const auto& [name, value] : *as_object(inner.at("properties"))) {
    if (name != field) fields.insert(name, value);
  }
  inner["properties"] = Generic(fields);
  properties[property] = Generic(inner);
  out["properties"] = Generic(properties);
  return Generic(out);
}

template <class Spec>
rfl::Generic definition(const Spec& spec) {
  Generic parameters = for_model(spec.params_schema);
  if (spec.name == "add_captions") {
    parameters = with_style_as_in(
        parameters, "How they all look: the same fields as `style` of set_text_style.");
  } else if (spec.name == "update_shape") {
    parameters =
        with_style_as_in(parameters, "Only what changes: the same fields as `style` of add_shape.");
  } else if (spec.name == "set_mask") {
    parameters = without(parameters, "mask", "searched");
  }
  return object({{"type", "function"},
                 {"function", object({{"name", spec.name},
                                      {"description", spec.description},
                                      {"parameters", parameters}})}});
}

}  // namespace

std::vector<rfl::Generic> tool_definitions(bool vision) {
  std::vector<rfl::Generic> tools;
  for (const OperationSpec& spec : operations()) tools.push_back(definition(spec));
  for (const PlannedEditTool& tool : planned_edit_tools()) tools.push_back(definition(tool));
  for (const PerceptionTool& tool : perception_tools()) {
    if (vision || !tool.needs_vision) tools.push_back(definition(tool));
  }
  return tools;
}

}  // namespace editor
