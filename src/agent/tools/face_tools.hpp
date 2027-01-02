// Blurring and following faces (plan 28 §4.4). The footage index knows where faces are; this turns
// it into ordinary masks and keyframes.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "agent/tools/planned_edits.hpp"

namespace editor {

/// The strength of the blur on faces, if nobody says otherwise.
/// At least; a face higher than 30 % of the picture gets more (`hiding` in face_tools.cpp).
inline constexpr int kFaceBlurPercent = 60;

struct BlurFaces {
  /// On video tracks.
  std::vector<std::string> clip_ids;
  /// By the ids of their file; all faces if absent. Those that are blurred already stay so.
  std::optional<std::vector<int>> faces = {};
  /// "blur" or "pixelate". What is left out stays as it is.
  std::optional<std::string> effect = {};
  std::optional<int> amount_percent = {};
  /// Takes the blur away, and nothing else.
  bool remove = false;
};
PlannedEdit plan_blur_faces(const ProjectDocument& document, const FootageIndexes& indexes,
                            const std::vector<AssetInfo>& assets, const BlurFaces& wanted);

struct FollowFace {
  std::string clip_id;
  /// Only for the shot it is in; in every other shot the largest.
  std::optional<int> face = {};
  /// Of the size at which the picture just covers the canvas.
  int zoom_percent = 100;
};
PlannedEdit plan_follow_face(const ProjectDocument& document, const FootageIndexes& indexes,
                             const std::vector<AssetInfo>& assets, const FollowFace& wanted);

/// `blur_faces` and `follow_face`.
PlannedEditTool blur_faces_tool();
PlannedEditTool follow_face_tool();

}  // namespace editor
