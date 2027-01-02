// Faces layer: where faces are, found on this Mac with Apple's Vision and joined over time (plan 28
// §4.4). It knows that there is a face, never whose.
#pragma once

#include <filesystem>
#include <functional>
#include <vector>

#include "footage/footage.hpp"
#include "model/stop.hpp"

namespace editor {

inline constexpr int kFacesVersion = 1;

/// Five pictures a second, from the file's start. `start_time`, because a file's picture can begin
/// late. `round=up`, because otherwise each picture is up to 100 ms later than its time, and a blur
/// would run ahead of the face.
inline constexpr const char* kFacePictures = "fps=5:start_time=0:round=up";

/// Looks at five pictures a second. `cuts` are those of `detect_cuts`; `on_position` gets the time
/// that was read. Throws Stopped and MediaError.
FacesData find_faces(const std::filesystem::path& path, Ms duration_ms, std::vector<Ms> cuts,
                     const std::function<void(Ms)>& on_position = nullptr,
                     const StopFlag* stop = nullptr);

/// The faces found in one picture.
using FaceBoxes = std::vector<FaceBox>;

/// Joins what was found, picture by picture in order of time, to faces that last. Every face ends
/// at a cut. Leaves out faces that were hardly seen, which mostly aren't any.
std::vector<Face> join_faces(const std::vector<FaceBoxes>& pictures, const std::vector<Ms>& cuts,
                             Ms duration_ms);

}  // namespace editor
