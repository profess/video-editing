#include "document/generic.hpp"

#include <utility>

namespace editor {

rfl::Generic object(Fields fields) {
  rfl::Generic::Object result;
  for (const auto& [name, value] : fields) result[name] = value;
  return {std::move(result)};
}

}  // namespace editor
