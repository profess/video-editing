#include "analysis/shots.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <optional>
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

namespace {

constexpr const char* kCompare = "scale=320:-2,scdet=threshold=10";

/// Whether two neighbouring keyframes leave room for a cut between them.
bool may_have_cut(const KeyPicture& before, const KeyPicture& now) {
  constexpr double kSameScene = 8;
  constexpr Ms kFarApart = 2'500;
  return now.difference >= kSameScene || now.at_ms - before.at_ms > kFarApart;
}

/// Where to look at every picture. The whole file if the keyframes rule out less than half of it:
/// then going over it twice saves nothing.
std::vector<Stretch> find_stretches(const std::filesystem::path& path, Ms duration_ms,
                                    const std::function<void(Ms)>& on_position,
                                    const StopFlag* stop) {
  std::vector<KeyPicture> keyframes;
  Ms at = 0;
  Ms unclear = 0;
  run_filters(path, MediaKind::video, kCompare,
              [&](const AVFrame& frame, std::int64_t) {
                const char* difference = frame_metadata(frame, "lavfi.scd.mafd");
                keyframes.push_back({at, difference ? std::strtod(difference, nullptr) : 100});
                if (keyframes.size() > 1) {
                  const KeyPicture& before = keyframes[keyframes.size() - 2];
                  if (may_have_cut(before, keyframes.back())) unclear += at - before.at_ms;
                }
                return !is_stopped(stop) && unclear <= duration_ms / 2;
              },
              {.keyframes_only = true, .on_position = [&](Ms position) {
                 at = position;
                 on_position(position);
               }});
  throw_if_stopped(stop);
  if (!keyframes.empty()) unclear += duration_ms - keyframes.back().at_ms;
  if (unclear > duration_ms / 2) return {{0, 0, duration_ms}};
  return choose_stretches(keyframes, duration_ms);
}

}  // namespace

std::vector<Stretch> choose_stretches(const std::vector<KeyPicture>& keyframes, Ms duration_ms) {
  if (keyframes.empty()) return {{0, 0, duration_ms}};
  std::vector<Stretch> stretches;
  const auto add = [&](Ms read_from, Ms start, Ms end) {
    if (end <= start) return;
    if (!stretches.empty() && stretches.back().end_ms == start) {
      stretches.back().end_ms = end;
    } else {
      stretches.push_back({read_from, start, end});
    }
  };
  /// Where to begin reading for what starts at this keyframe.
  const auto lead = [&](std::size_t i) { return i > 0 ? keyframes[i - 1].at_ms : 0; };
  add(0, 0, keyframes.front().at_ms);
  for (std::size_t i = 1; i < keyframes.size(); ++i) {
    if (may_have_cut(keyframes[i - 1], keyframes[i])) {
      add(lead(i - 1), keyframes[i - 1].at_ms, keyframes[i].at_ms);
    }
  }
  add(lead(keyframes.size() - 1), keyframes.back().at_ms, duration_ms);
  return stretches;
}

std::vector<Ms> detect_cuts(const std::filesystem::path& path, Ms duration_ms,
                            const std::function<void(double)>& on_progress, const StopFlag* stop) {
  constexpr double kFirstPass = 0.2;  // of the progress
  const auto report = [&](double share) {
    if (on_progress) on_progress(std::min(share, 1.0));
  };
  const auto length = static_cast<double>(std::max<Ms>(duration_ms, 1));
  const std::vector<Stretch> stretches = find_stretches(
      path, duration_ms, [&](Ms at) { report(kFirstPass * static_cast<double>(at) / length); },
      stop);

  double whole = 0;
  for (const Stretch& s : stretches) whole += static_cast<double>(s.end_ms - s.read_from_ms);
  double done = 0;
  std::vector<Ms> cuts;
  for (const Stretch& stretch : stretches) {
    const bool to_the_end = stretch.end_ms >= duration_ms;
    run_filters(path, MediaKind::video, kCompare,
                [&](const AVFrame& frame, std::int64_t) {
                  if (const char* seconds = frame_metadata(frame, "lavfi.scd.time")) {
                    const Ms cut = seconds_to_ms(std::strtod(seconds, nullptr));
                    if (cut > stretch.start_ms && cut <= stretch.end_ms) cuts.push_back(cut);
                  }
                  return !is_stopped(stop);
                },
                {.start_ms = stretch.read_from_ms,
                 .end_ms = to_the_end ? std::nullopt : std::optional(stretch.end_ms),
                 .on_position = [&](Ms at) {
                   const auto read = static_cast<double>(at - stretch.read_from_ms);
                   report(kFirstPass + (1 - kFirstPass) * (done + read) / whole);
                 }});
    throw_if_stopped(stop);
    done += static_cast<double>(stretch.end_ms - stretch.read_from_ms);
  }
  return cuts;
}

ShotsData detect_shots(const std::filesystem::path& path, Ms duration_ms,
                       const std::function<void(double)>& on_progress, const StopFlag* stop) {
  return build_shots(detect_cuts(path, duration_ms, on_progress, stop), duration_ms);
}

}  // namespace editor
