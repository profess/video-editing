#include "analysis/motion.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "media/media_file.hpp"

namespace editor {

std::vector<int> without_cuts(const std::vector<int>& windows) {
  std::vector<int> result = windows;
  for (std::size_t i = 1; i + 1 < windows.size(); ++i) {
    const auto [least, most] = std::minmax({windows[i - 1], windows[i], windows[i + 1]});
    result[i] = windows[i - 1] + windows[i] + windows[i + 1] - least - most;
  }
  return result;
}

MotionData measure_motion(const std::filesystem::path& path,
                          const std::function<void(Ms)>& on_position, const StopFlag* stop) {
  std::vector<int> windows;
  // `start_time`, because a picture can begin late.
  run_filters(path, MediaKind::video,
              "fps=10:start_time=0,scale=160:-2,format=gray,scdet=threshold=100",
              [&](const AVFrame& frame, std::int64_t) {
                const char* difference = frame_metadata(frame, "lavfi.scd.mafd");
                const double percent = difference ? std::strtod(difference, nullptr) : 0;
                windows.push_back(static_cast<int>(std::lround(100 * percent)));
                return !is_stopped(stop);
              },
              {.on_position = on_position});
  throw_if_stopped(stop);
  return {without_cuts(windows)};
}

}  // namespace editor
