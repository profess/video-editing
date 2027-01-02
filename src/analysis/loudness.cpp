#include "analysis/loudness.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "media/media_file.hpp"

namespace editor {
namespace {

constexpr int kSilent = -700;

/// Tenths of LUFS, never below -700. Silence has no loudness. Without a value: `otherwise`.
int tenths(const AVFrame& frame, const char* key, int otherwise) {
  constexpr double kQuietest = -70;
  const char* value = frame_metadata(frame, key);
  if (!value) return otherwise;
  const double lufs = std::strtod(value, nullptr);
  return static_cast<int>(std::lround(10 * (lufs > kQuietest ? lufs : kQuietest)));
}

}  // namespace

LoudnessData measure_loudness(const std::filesystem::path& path,
                              const std::function<void(Ms)>& on_position, const StopFlag* stop) {
  LoudnessData data;
  // Without `aresample`, a hole in the sound would move everything after it.
  run_filters(path, MediaKind::audio, "aresample=async=1:first_pts=0,ebur128=metadata=1",
              [&](const AVFrame& frame, std::int64_t) {
                // The last frame has no values if it is shorter than 100 ms.
                const int before = data.windows.empty() ? kSilent : data.windows.back();
                data.windows.push_back(tenths(frame, "lavfi.r128.M", before));
                data.whole_db10 = tenths(frame, "lavfi.r128.I", data.whole_db10);
                return !is_stopped(stop);
              },
              {.on_position = on_position});
  throw_if_stopped(stop);
  // Each value is about the 400 ms before the end of its frame. The one after it is about the
  // 400 ms around its start.
  if (!data.windows.empty()) {
    std::shift_left(data.windows.begin(), data.windows.end(), 1);
    if (data.windows.size() > 1) data.windows.back() = data.windows[data.windows.size() - 2];
  }
  return data;
}

}  // namespace editor
