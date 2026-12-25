// Builds an OperationSpec from a params struct and a function. Included only by the modules
// that define operations, because it pulls in reflect-cpp's JSON code, which is slow to compile.
#pragma once

#include <rfl/json.hpp>
#include <string>
#include <utility>

#include "operations/support/params.hpp"

namespace editor {

/// Reads checked params into the struct. Rules that span fields go in two optional members of the
/// struct: static `check_item(op, path, item)` for one list item, and `check(op)` for the whole.
template <class Params>
Params read_params(const std::string& op, const rfl::Generic& schema, const rfl::Generic& given) {
  ItemCheck check_item;
  if constexpr (requires { &Params::check_item; }) check_item = &Params::check_item;
  auto params = rfl::from_generic<Params>(check_params(op, schema, given, check_item));
  if (!params) throw OperationError(op, "params_invalid", params.error().what());
  if constexpr (requires { params->check(op); }) params->check(op);
  return std::move(*params);
}

/// An edit: `run(ProjectDocument&, const Params&, const EditContext&) -> CreatedIds`.
template <class Params, class Run>
OperationSpec edit_spec(std::string name, std::string description, Run run) {
  rfl::Generic schema = flat_schema(rfl::json::to_schema<Params>());
  auto edit = [name, schema, run](ProjectDocument& document, const rfl::Generic& params,
                                  const EditContext& context) -> CreatedIds {
    return run(document, read_params<Params>(name, schema, params), context);
  };
  return {std::move(name), std::move(description), std::move(schema), std::move(edit), nullptr};
}

/// A read-only tool: `run(const ProjectDocument&, const Params&, const EditContext&)`.
template <class Params, class Run>
OperationSpec read_spec(std::string name, std::string description, Run run) {
  rfl::Generic schema = flat_schema(rfl::json::to_schema<Params>());
  auto read = [name, schema, run](const ProjectDocument& document, const rfl::Generic& params,
                                  const EditContext& context) -> rfl::Generic {
    return run(document, read_params<Params>(name, schema, params), context);
  };
  return {std::move(name), std::move(description), std::move(schema), nullptr, std::move(read)};
}

}  // namespace editor
