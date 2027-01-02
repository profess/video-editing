#include "footage/mix_loudness.hpp"

#include <algorithm>
#include <cmath>
#include <set>

#include "document/animation.hpp"
#include "document/generic.hpp"
#include "document/properties.hpp"
#include "document/time_map.hpp"

namespace editor {
namespace {

/// A window is about the 400 ms around its time.
constexpr Ms kHalfBlock = 200;
constexpr int kNothing = -700;  // tenths of LUFS

double power_of(int db10) { return std::pow(10, db10 / 100.0); }
double decibels10(double power) { return 100 * std::log10(power); }

/// The mean of the powers that are loud enough.
std::optional<int> gated(std::vector<double> powers) {
  const auto mean = [&]() -> double {
    double sum = 0;
    for (const double power : powers) sum += power;
    return sum / static_cast<double>(powers.size());
  };
  std::erase_if(powers, [](double power) { return power <= power_of(kNothing); });
  if (powers.empty()) return std::nullopt;
  const double least = mean() / 10;  // 10 LU under the mean
  std::erase_if(powers, [&](double power) { return power < least; });
  return static_cast<int>(std::lround(decibels10(mean())));
}

bool is_muted_track(const Track& track) {
  return track.visit([](const auto& t) {
    if constexpr (requires { t.muted; }) return raw(t.muted);
    return false;
  });
}

const LoudnessData* loudness_layer(const FootageIndexes& indexes, const std::string& asset_id) {
  const auto index = indexes.find(asset_id);
  return index == indexes.end() ? nullptr : ready(index->second.layers.loudness);
}

/// Of a clip at timeline time `at`: its volume and fades.
double gain_of(const Clip& clip, Ms at) {
  const std::vector<Keyframe>* keyframes = keyframes_of(clip, "volume_percent");
  const double volume = keyframes ? value_at(*keyframes, static_cast<double>(source_at(clip, at)),
                                             clip_property("volume_percent").limits)
                                  : volume_percent(clip);
  const Fades fades = fades_of(clip);
  const auto part = [](Ms of, Ms whole) {
    return whole == 0 ? 1.0 : std::min(1.0, static_cast<double>(of) / static_cast<double>(whole));
  };
  return volume / 100 * part(at - clip.timeline_start_ms, fades.in) *
         part(end_ms(clip) - at, fades.out);
}

/// False in a freeze, and where a clip with points is too slow or too fast.
bool is_heard_at(const Clip& clip, Ms at) {
  if (!has_time_map(clip)) return true;
  const std::vector<TimeLine> lines = lines_of(clip);
  const auto now = std::ranges::find_if(
      lines, [&](const TimeLine& line) { return at - clip.timeline_start_ms < line.end_ms; });
  return now != lines.end() && is_line_heard(clip, *now);
}

}  // namespace

std::optional<int> loudness_of(const LoudnessData& data, Ms source_in, Ms source_out) {
  if (data.windows.empty()) return std::nullopt;
  const auto count = static_cast<Ms>(data.windows.size());
  std::vector<double> powers;
  for (Ms i = (std::max<Ms>(source_in, 0) + kHalfBlock + kWindowMs - 1) / kWindowMs;
       i < count && i * kWindowMs + kHalfBlock <= source_out; ++i) {
    powers.push_back(power_of(data.windows[static_cast<std::size_t>(i)]));
  }
  if (powers.empty()) {
    const Ms nearest =
        std::clamp<Ms>(divide((source_in + source_out) / 2, kWindowMs), 0, count - 1);
    powers.push_back(power_of(data.windows[static_cast<std::size_t>(nearest)]));
  }
  return gated(std::move(powers));
}

bool is_heard(const Track& track, const Clip& clip) {
  return !is_muted_track(track) && !is_silent(clip) && !is_disabled(clip);
}

std::optional<int> mix_loudness(const ProjectDocument& document, const FootageIndexes& indexes) {
  const double master = master_volume_percent(document) / 100.0;
  std::vector<double> powers(static_cast<std::size_t>(duration_ms(document) / kWindowMs + 1), 0.0);
  for (const Track& track : document.tracks) {
    const std::vector<Clip>* clips = clips_of(track);
    if (!clips) continue;
    const double track_gain = master * sound_of(track).volume_percent / 100.0;
    for (const Clip& clip : *clips) {
      const LoudnessData* data = loudness_layer(indexes, clip.asset_id);
      if (!data || data->windows.empty() || !is_heard(track, clip)) continue;
      const auto last = static_cast<Ms>(data->windows.size()) - 1;
      for (Ms i = (clip.timeline_start_ms + kWindowMs - 1) / kWindowMs;
           i * kWindowMs < end_ms(clip); ++i) {
        const Ms at = i * kWindowMs;
        if (!is_heard_at(clip, at)) continue;
        const Ms window = std::clamp<Ms>(divide(source_at(clip, at), kWindowMs), 0, last);
        const int loudness = data->windows[static_cast<std::size_t>(window)];
        if (loudness <= kNothing) continue;  // no gain makes nothing heard
        const double gain = track_gain * gain_of(clip, at);
        powers[static_cast<std::size_t>(i)] += gain * gain * power_of(loudness);
      }
    }
  }
  return gated(std::move(powers));
}

std::vector<std::string> without_loudness(const ProjectDocument& document,
                                          const FootageIndexes& indexes) {
  std::set<std::string> files;
  for (const Track& track : document.tracks) {
    const std::vector<Clip>* clips = clips_of(track);
    if (!clips) continue;
    for (const Clip& clip : *clips) {
      if (!is_heard(track, clip) || loudness_layer(indexes, clip.asset_id)) continue;
      const auto index = indexes.find(clip.asset_id);
      if (index == indexes.end()) {
        files.insert(clip.asset_id);
      } else if (const auto& layer = index->second.layers.loudness;
                 !layer || layer->status != LayerStatus::skipped) {  // skipped: it has no sound
        files.insert(index->second.filename);
      }
    }
  }
  return {files.begin(), files.end()};
}

}  // namespace editor
