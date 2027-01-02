// What differs between two versions of a document, for reviewing a proposal.
#pragma once

#include <string>
#include <vector>

#include "document/document.hpp"

namespace editor {

/// One label each; where several fit, the first of these.
enum class ChangeKind { created, removed, changed, moved };

struct DocumentChange {
  enum class Item { clip, text, shape, track, captions, project };

  std::string id;
  Item item = Item::clip;
  ChangeKind kind = ChangeKind::changed;
  /// Changed, and its start, track or order is new too.
  bool also_moved = false;
  /// "Main (video)": of the new document, except for what was removed.
  std::string track;
  std::string text;      // of a text; the kind of a shape
  std::string asset_id;  // of a clip
  Ms start_ms = 0;
  /// Of `captions`: how many texts of the caption track. They aren't listed one by one.
  int count = 1;
};

/// By id, never by position: clips, shapes and texts in the order of `after`, then removed ones,
/// then captions, one entry for each kind of change, then tracks, then the project itself: only the
/// volume of the video.
std::vector<DocumentChange> compare_documents(const ProjectDocument& before,
                                              const ProjectDocument& after);

}  // namespace editor
