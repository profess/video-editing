#include "operations/apply_group.hpp"

#include <algorithm>
#include <iterator>

#include "operations/registry.hpp"
#include "operations/support/params.hpp"

namespace editor {

rfl::Generic object(Fields fields) {
  rfl::Generic::Object result;
  for (const auto& [name, value] : fields) result[name] = value;
  return {std::move(result)};
}

OperationRequest request(std::string op, Fields params) { return {std::move(op), object(params)}; }

GroupResult apply_one(const ProjectDocument& document, const OperationRequest& request,
                      const EditContext& context) {
  OperationResult edited = apply_operation(document, request.op, request.params, context);
  const auto spec = std::ranges::find(operations(), request.op, &OperationSpec::name);
  GroupResult result{std::move(edited.document), {}};
  result.operations.push_back({request.op,
                               check_params(request.op, spec->params_schema, request.params),
                               std::move(edited.created_ids)});
  return result;
}

GroupResult apply_group(const ProjectDocument& document,
                        const std::vector<OperationRequest>& requests, const EditContext& context) {
  GroupResult result{document, {}};
  for (const OperationRequest& request : requests) {
    GroupResult step = apply_one(result.document, request, context);
    result.document = std::move(step.document);
    std::ranges::move(step.operations, std::back_inserter(result.operations));
  }
  return result;
}

GroupResult replay_group(const ProjectDocument& document,
                         const std::vector<AppliedOperation>& recorded,
                         const std::vector<AssetInfo>& assets, Actor actor) {
  GroupResult result{document, recorded};
  for (const AppliedOperation& operation : recorded) {
    std::size_t used = 0;
    const auto next_id = [&] {
      if (used == operation.created_ids.size()) {
        throw ReplayMismatch(operation.op + " created more items than before");
      }
      return operation.created_ids[used++];
    };
    const EditContext context{.assets = assets, .new_id = next_id, .actor = actor};
    result.document =
        apply_operation(result.document, operation.op, operation.params, context).document;
    if (used != operation.created_ids.size()) {
      throw ReplayMismatch(operation.op + " created fewer items than before");
    }
  }
  return result;
}

}  // namespace editor
