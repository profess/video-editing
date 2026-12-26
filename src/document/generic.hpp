// Small helpers for reflect-cpp's values: JSON objects, and fields with a description or limits.
#pragma once

#include <initializer_list>
#include <rfl.hpp>
#include <string>
#include <utility>

namespace editor {

using Fields = std::initializer_list<std::pair<std::string, rfl::Generic>>;

/// A JSON object, for params that hold one.
rfl::Generic object(Fields fields);

/// Unwraps a field from its description, default and limits.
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
