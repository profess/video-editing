// Mistakes that an edit can leave behind and that can be found without looking at the picture
// (plan 14 §4.3).
#pragma once

#include <string>
#include <vector>

#include "document/timeline.hpp"
#include "footage/footage.hpp"

namespace editor {

struct EditIssue {
  /// `cut_in_word`, `short_clip`, `no_picture`, `text_past_video`, `fade_past_video` or
  /// `faces_not_searched`.
  std::string rule;
  /// The clip or text; empty for `no_picture`.
  std::string item_id;
  /// Where the problem is on the timeline.
  Ms start_ms = 0;
  Ms end_ms = 0;
  /// For the model and the user.
  std::string message;
  /// Equal before and after an edit if it is the same issue.
  std::string key;
};

/// All of them, in timeline order.
std::vector<EditIssue> find_issues(const ProjectDocument& document, const FootageIndexes& indexes,
                                   const std::vector<AssetInfo>& assets);

/// Those of `after` that the edit made. Issues that only moved are not new.
std::vector<EditIssue> new_issues(const std::vector<EditIssue>& before,
                                  const std::vector<EditIssue>& after, Ms one_frame);

}  // namespace editor
