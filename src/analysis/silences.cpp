#include "analysis/silences.hpp"

#include <algorithm>
#include <cstdlib>

#include "media/media_file.hpp"

namespace editor {

SilencesData detect_silences(const std::filesystem::path& path, Ms duration_ms,
                             const StopFlag* stop) {
  constexpr Ms kShortest = 500;
  SilencesData data;
  std::optional<Ms> start;
  const auto close = [&](Ms end) {
    end = std::min(end, duration_ms);
    if (start && end - *start >= kShortest) data.items.push_back({*start, end});
    start.reset();
  };
  const auto time = [&](const AVFrame& frame, const char* key) -> std::optional<Ms> {
    const char* seconds = frame_metadata(frame, key);
    if (!seconds) return std::nullopt;
    return std::max<Ms>(seconds_to_ms(std::strtod(seconds, nullptr)), 0);
  };
  const Ms end =
      run_filters(path, MediaKind::audio, "silencedetect=noise=-35dB:d=0.5,aformat=sample_fmts=s16",
                  [&](const AVFrame& frame, std::int64_t) {
                    const auto begins = time(frame, "lavfi.silence_start");
                    const auto ends = time(frame, "lavfi.silence_end");
                    // One long frame can end a silence and begin the next.
                    const bool ends_first = begins && ends && *ends <= *begins;
                    if (ends_first) close(*ends);
                    if (begins) start = begins;
                    if (ends && !ends_first) close(*ends);
                    return !is_stopped(stop);
                  });
  throw_if_stopped(stop);
  close(end);  // a silence still open runs to the end of the sound
  return data;
}

}  // namespace editor
