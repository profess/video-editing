// What a drag on the timeline means as operations. The preview is the real operations' result on
// a copy, so nothing here repeats their rules (plan 13 §2.2).
#pragma once

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "operations/apply_group.hpp"
#include "timeline/snapping.hpp"

namespace editor {

enum class DragKind { move, trim_start, trim_end };

struct OnTrack {
  std::string id;
};
struct OnNewTrack {
  /// "video" or "audio".
  std::string kind;
};
/// Where the pointer is. Empty: not over a place for clips.
using Destination = std::variant<std::monostate, OnTrack, OnNewTrack>;

struct DragResult {
  /// Empty if nothing would change.
  std::vector<OperationRequest> operations;
  /// The document after them. Items that would be new have ids that start with "preview".
  std::optional<ProjectDocument> preview;
  /// Why it can't be done, for the user.
  std::optional<std::string> rejection;
};

/// With `ripple`, a trim moves what comes later.
DragResult clip_drag(const ProjectDocument& document, const EditContext& context,
                     const std::string& clip_id, DragKind kind, Ms delta, bool ripple,
                     const Destination& destination, const SnapContext& snap);

DragResult text_drag(const ProjectDocument& document, const EditContext& context,
                     const std::string& text_id, DragKind kind, Ms delta,
                     const Destination& destination, const SnapContext& snap);

/// A file from the library, dropped with its start at `at`.
DragResult media_drop(const ProjectDocument& document, const EditContext& context,
                      const std::string& asset_id, Ms at, const Destination& destination,
                      const SnapContext& snap);

inline constexpr const char* kPreviewId = "preview";

}  // namespace editor
