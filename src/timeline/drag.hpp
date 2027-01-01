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

/// Brings an edge of a clip to a time, as far as its file goes and one frame remains. Empty if
/// nothing changes. With `ripple` what comes later moves along; without it the other edge stays.
std::vector<OperationRequest> trim_to(const ProjectDocument& document, const EditContext& context,
                                      const Clip& clip, DragKind edge, Ms to, bool ripple);

/// With `ripple`, a trim moves what comes later. With `overwrite`, a moved clip replaces what lies
/// there instead of being inserted.
DragResult clip_drag(const ProjectDocument& document, const EditContext& context,
                     const std::string& clip_id, DragKind kind, Ms delta, bool ripple,
                     const Destination& destination, const SnapContext& snap,
                     bool overwrite = false);

DragResult text_drag(const ProjectDocument& document, const EditContext& context,
                     const std::string& text_id, DragKind kind, Ms delta,
                     const Destination& destination, const SnapContext& snap);
DragResult shape_drag(const ProjectDocument& document, const EditContext& context,
                      const std::string& shape_id, DragKind kind, Ms delta,
                      const Destination& destination, const SnapContext& snap);

/// A file from the library, dropped with its start at `at`.
DragResult media_drop(const ProjectDocument& document, const EditContext& context,
                      const std::string& asset_id, Ms at, const Destination& destination,
                      const SnapContext& snap, bool overwrite = false);

inline constexpr const char* kPreviewId = "preview";

}  // namespace editor
