#include "analysis/shots.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

#include "media/media_file.hpp"

namespace editor {

ShotsData build_shots(std::vector<Ms> cuts, Ms duration_ms) {
  constexpr Ms kShortest = 1'000;
  constexpr Ms kLongest = 10'000;
  std::erase_if(cuts, [&](Ms cut) { return cut <= 0 || cut >= duration_ms; });
  cuts.push_back(duration_ms);
  std::ranges::sort(cuts);

  std::vector<std::pair<Ms, Ms>> merged;
  Ms start = 0;
  for (const Ms cut : cuts) {
    if (!merged.empty() && cut - start < kShortest) {
      merged.back().second = cut;
    } else {
      merged.emplace_back(start, cut);
    }
    start = cut;
  }
  if (merged.size() > 1 && merged[0].second - merged[0].first < kShortest) {
    merged[1].first = merged[0].first;
    merged.erase(merged.begin());
  }

  ShotsData shots;
  for (const auto& [from, to] : merged) {
    const Ms length = to - from;
    const Ms parts = std::max<Ms>(1, (length + kLongest - 1) / kLongest);
    const auto edge = [&](Ms part) {  // halves round to even, as in the web app
      return from + static_cast<Ms>(std::nearbyint(static_cast<double>(part * length) /
                                                   static_cast<double>(parts)));
    };
    for (Ms part = 0; part < parts; ++part) {
      shots.items.push_back({edge(part), edge(part + 1), std::nullopt});
    }
  }
  return shots;
}

ShotsData detect_shots(const std::filesystem::path& path, Ms duration_ms, const StopFlag* stop) {
  std::vector<Ms> cuts;
  run_filters(path, MediaKind::video, "scale=320:-2,scdet=threshold=10", [&](const AVFrame& frame) {
    if (const char* seconds = frame_metadata(frame, "lavfi.scd.time")) {
      cuts.push_back(seconds_to_ms(std::strtod(seconds, nullptr)));
    }
    return !is_stopped(stop);
  });
  throw_if_stopped(stop);
  return build_shots(std::move(cuts), duration_ms);
}

}  // namespace editor
