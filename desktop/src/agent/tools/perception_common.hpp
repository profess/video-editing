// Shared by the modules that define perception tools. Included only by them, because it pulls in
// reflect-cpp's JSON code, which is slow to compile.
#pragma once

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "agent/tools/perception.hpp"
#include "document/generic.hpp"
#include "document/text.hpp"
#include "document/timeline.hpp"
#include "operations/support/make_spec.hpp"

namespace editor {

using Time = rfl::Validator<Ms, rfl::Minimum<0>>;
using TrackId = rfl::Description<"Track to inspect. Defaults to the main video track.",
                                 std::optional<std::string>>;
using Start = rfl::Description<"Timeline start (ms).", Time>;
using End = rfl::Description<"Timeline end (ms).", Time>;

/// The given media track, or the main track without an id. Frames need a video track.
inline const Track& inspect_track(const ProjectDocument& document, const std::string& op,
                                  const std::optional<std::string>& id) {
  const Track* track = id ? find_track(document, *id) : &main_track(document);
  if (!track)
    throw OperationError(op, "track_not_found", "no track with id " + id.value_or(""), "track_id");
  if (is_overlay(*track) || (op == "view_frames" && !is_video(*track))) {
    throw OperationError(op, "track_kind_mismatch", "select a compatible media track", "track_id");
  }
  return *track;
}

inline rfl::Generic::Array to_array(const std::vector<std::string>& names) {
  return {names.begin(), names.end()};
}

inline rfl::Generic span(Ms start, Ms end) {
  return object({{"start_ms", start}, {"end_ms", end}});
}

inline rfl::Generic span(Ms start, Ms end, const std::string& text) {
  return object({{"start_ms", start}, {"end_ms", end}, {"text", strip(text)}});
}

/// `run(const ProjectDocument&, const Params&, PerceptionContext&) -> PerceptionResult`.
template <class Params, class Run>
PerceptionTool tool(std::string name, std::string description, Run run, bool needs_vision = false) {
  rfl::Generic schema = flat_schema(rfl::json::to_schema<Params>());
  auto checked = [name, schema, run](const ProjectDocument& document, const rfl::Generic& arguments,
                                     PerceptionContext& context) {
    return run(document, read_params<Params>(name, schema, arguments), context);
  };
  return {std::move(name), std::move(description), std::move(schema), needs_vision,
          std::move(checked)};
}

}  // namespace editor
