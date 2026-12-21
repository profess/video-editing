// Params checking, driven by the JSON Schema generated from the params struct.
//
// reflect-cpp's own errors leave out list positions, and it rejects numbers a model may well
// send ("5", 5.0). So params are first checked against their schema, which finds the exact
// field at fault and converts such values as the web app does, then read into the struct.
#pragma once

#include <functional>
#include <rfl.hpp>
#include <string>

#include "operations/operation.hpp"

namespace editor {

/// Turns a schema written by reflect-cpp into the flat form the web app sends the model: no
/// `$ref`, one object per field instead of `allOf`, and `default: null` on optional fields.
rfl::Generic flat_schema(const std::string& generated);

/// A rule across the fields of one list item. Gets the operation, the item's path
/// (`ranges.0`) and the item with its values converted.
using ItemCheck =
    std::function<void(const std::string& op, const std::string& path, const rfl::Generic& item)>;

/// Checks `params` against a flat schema and returns them with lenient values converted and
/// omitted fields set to their defaults.
/// Throws OperationError `params_invalid` naming the first field at fault. `check_item` runs on
/// each list item as soon as its own fields have passed, so errors come in the web app's order.
rfl::Generic check_params(const std::string& op, const rfl::Generic& schema,
                          const rfl::Generic& params, const ItemCheck& check_item = nullptr);

/// Unwraps a params field from its description, default and limits.
template <class T>
const auto& raw(const T& field) {
  if constexpr (
      requires {
        typename T::ReflectionType;
        field.value();
      } ||
      requires {
        typename T::Type;
        field.value();
      }) {
    return raw(field.value());
  } else {
    return field;
  }
}

}  // namespace editor
