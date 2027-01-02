// Captions on the picture, made from the transcript (plan 23 §4.6). Not the descriptions of shots,
// which `src/footage/` calls captions.
#pragma once

#include <functional>
#include <optional>
#include <string>

#include "agent/tools/planned_edits.hpp"

namespace editor {

/// What one `add_captions` accepts.
inline constexpr std::size_t kMaxInRequest = 500;

struct CaptionOptions {
  /// Whose speech; the main track if empty.
  std::string track_id;
  /// Absent: `usual_captions` decides.
  std::optional<int> max_words;
  std::optional<std::string> look;
  /// "top", "center" or "bottom"; empty: bottom.
  std::string position;
};

struct UsualCaptions {
  std::string look;
  int max_words = 0;
};
/// What captions look like if nobody says: `highlight` with 3 words on a high video, otherwise
/// `plain` with 4.
UsualCaptions usual_captions(const ProjectSettings& settings);

/// The `style` of `add_captions` for a look and a position: "top", "center" or "bottom".
rfl::Generic caption_style(const std::string& look, const std::string& position,
                           const ProjectSettings& settings);

/// The operations that replace the captions of a project. The agent and the window both use it.
PlannedEdit plan_captions(const ProjectDocument& document, const FootageIndexes& indexes,
                          const CaptionOptions& options);

/// Whether captions can be made of what is said on a track. `waiting`: not all of it is
/// transcribed.
enum class Speech { none, waiting, ready };
Speech speech_on(const Track& track,
                 const std::function<const FootageLayers&(const std::string& asset_id)>& layers_of);

/// `make_captions`.
PlannedEditTool make_captions_tool();

}  // namespace editor
