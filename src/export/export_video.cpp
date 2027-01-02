#include "export/export_video.hpp"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>

#include "document/generic.hpp"
#include "document/made_needs.hpp"
#include "engine/drawing/offscreen.hpp"
#include "engine/sound/mixer.hpp"
#include "engine/video/frame_times.hpp"
#include "engine/video/made_picture.hpp"
#include "engine/video/video_source.hpp"
#include "export/movie_writer.hpp"
#include "media/still.hpp"

namespace editor {
namespace {

/// Looks like x264 at CRF 18, which the web app uses (plans/results/13-stage5-export.md).
constexpr int kQuality = 70;
constexpr std::int64_t kAheadUs = 300'000;
constexpr std::size_t kPictures = 16;
/// Decoding from the last key frame may take a few seconds, but not this long.
constexpr std::chrono::seconds kPatience{30};

/// The exact pictures of the clips on the screen, each from a decoder of its own.
class ExactPictures {
 public:
  ExactPictures(const ExportRequest& request, const Facts& facts)
      : request_(request), facts_(facts), smooth_(smooth_clips(request.document)) {}

  LayerPicture get(const VideoLayer& layer) {
    if (facts_.at(layer.asset_id).is_still) return with(layer, still(layer.asset_id), 0);
    const MadeFile* made = made_picture(request_.made, layer.clip_id);
    auto& source = sources_[layer.clip_id];
    try {
      if (!source) {
        source = std::make_unique<VideoSource>(
            made ? made->path : request_.files.at(layer.asset_id), kPictures, [this] {
              const std::scoped_lock lock(mutex_);
              changed_.notify_all();
            });
      }
    } catch (const std::exception& error) {
      fail(layer.asset_id, error.what());
    }
    const std::int64_t us =
        picture_time_us(layer.source_frame, layer.source_ms, facts_.at(layer.asset_id).rate, made,
                        smooth_.contains(layer.clip_id));
    source->want(us, kAheadUs);
    const auto until = std::chrono::steady_clock::now() + kPatience;
    while (true) {
      std::unique_lock lock(mutex_);
      VideoSource::Shown shown = source->picture_at(us);
      if (shown.exact && shown.picture) {
        return with(layer, std::move(*shown.picture), source->rotation());
      }
      const std::string error = source->error();
      if (!error.empty()) fail(layer.asset_id, error);
      if (std::chrono::steady_clock::now() > until) fail(layer.asset_id, "it can't be decoded");
      changed_.wait_for(lock, std::chrono::milliseconds(20));
    }
  }

  /// Closes the files of clips that are over, and forgets the stills that weren't used since the
  /// last call.
  void keep_only(const std::set<std::string>& clips) {
    std::erase_if(sources_, [&](const auto& entry) { return !clips.contains(entry.first); });
    std::erase_if(stills_, [&](const auto& entry) { return !stills_used_.contains(entry.first); });
    stills_used_.clear();
  }

 private:
  static LayerPicture with(const VideoLayer& layer, Picture picture, int rotation) {
    return {.place = layer.place,
            .rotation = rotation,
            .picture = std::move(picture),
            .look = layer.look,
            .effects = layer.effects,
            .source_ms = layer.source_ms};
  }

  const Picture& still(const std::string& asset_id) {
    stills_used_.insert(asset_id);
    Picture& picture = stills_[asset_id];
    try {
      if (!picture.pixels) {
        picture.pixels = read_still(request_.files.at(asset_id), kStillLongest);
      }
    } catch (const std::exception& error) {
      fail(asset_id, error.what());
    }
    return picture;
  }

  [[noreturn]] void fail(const std::string& asset_id, const std::string& reason) const {
    const AssetInfo* asset = find_asset(request_.assets, asset_id);
    throw std::runtime_error((asset ? asset->original_filename : asset_id) + ": " + reason);
  }

  const ExportRequest& request_;
  const Facts& facts_;
  const std::set<std::string> smooth_;
  std::mutex mutex_;
  std::condition_variable changed_;
  std::map<std::string, Picture> stills_;  // by asset id
  std::set<std::string> stills_used_;
  std::map<std::string, std::unique_ptr<VideoSource>> sources_;  // by clip id; closed first
};

std::string name_of(const ExportRequest& request, const std::string& asset_id) {
  const AssetInfo* asset = find_asset(request.assets, asset_id);
  return asset ? asset->original_filename : asset_id;
}

/// A clip must not look or sound other than the user set it without being told.
void check_made(const ExportRequest& request) {
  const auto smooth = clips_with_smooth_motion(request.document, request.assets);
  if (!request.can_smooth_motion && !smooth.empty()) {
    throw std::runtime_error("smooth slow motion needs macOS 15.4; switch it off for " +
                             std::to_string(smooth.size()) +
                             (smooth.size() == 1 ? " clip" : " clips") + " to export");
  }
  for (const MadeNeed& need : made_needs(request.document, request.assets, true)) {
    if (request.use_original.contains(need.clip->id)) continue;
    const auto made = request.made.find(need.clip->id);
    const bool sound = need.kind == MadeKind::sound;
    if (made != request.made.end() && (sound ? made->second.sound : made->second.picture)) continue;
    throw std::runtime_error(name_of(request, need.clip->asset_id) + ": the improved " +
                             (sound ? "sound" : "picture") + " of clip " + need.clip->id +
                             " isn't ready");
  }
}

/// The mixer plays unreadable files as silence, which must not happen unnoticed here.
void check_sound(const ExportRequest& request, const AudioPlan& plan) {
  std::set<std::filesystem::path> seen;
  for (const AudioPlanEntry& entry : plan.entries) {
    const auto made = request.made.find(entry.clip_id);
    try {
      const std::filesystem::path& file = made != request.made.end() && made->second.sound
                                              ? made->second.sound->path
                                              : request.files.at(entry.asset_id);
      if (seen.insert(file).second) const SoundReader reader(file);
    } catch (const std::exception& error) {
      throw std::runtime_error(name_of(request, entry.asset_id) + ": " + error.what());
    }
  }
}

bool write_movie(const ExportRequest& request, const std::filesystem::path& path,
                 const std::function<bool(double)>& on_progress) {
  const ProjectDocument& document = request.document;
  const int width = static_cast<int>(raw(document.settings.width));
  const int height = static_cast<int>(raw(document.settings.height));
  const int fps = fps_of(document);
  const std::int64_t frames = frame_count(document);
  const Facts facts = facts_of(request.assets);
  const AudioPlan plan = audio_plan(document, facts);
  check_made(request);
  check_sound(request, plan);

  Offscreen screen(width, height);
  MovieWriter movie(path, {.width = width, .height = height, .fps = fps, .quality = kQuality});
  Mixer mixer(plan, request.files, request.made);
  ExactPictures pictures(request, facts);
  std::vector<float> sound;
  std::int64_t heard = 0;
  for (std::int64_t number = 0; number < frames; ++number) {
    if (!on_progress(static_cast<double>(number) / static_cast<double>(frames))) return false;
    PreviewFrame frame{.width = width, .height = height, .exact = true, .complete = true};
    std::set<std::string> clips;
    for (const SceneLayer& layer : scene_at(document, number, facts)) {
      if (const auto* video = std::get_if<VideoLayer>(&layer)) {
        clips.insert(video->clip_id);
        frame.layers.emplace_back(pictures.get(*video));
      } else if (const auto* solid = std::get_if<SolidLayer>(&layer)) {
        frame.layers.emplace_back(*solid);
      } else if (const auto* shape = std::get_if<ShapeLayer>(&layer)) {
        frame.layers.emplace_back(*shape);
      } else {
        frame.layers.emplace_back(std::get<TextLayer>(layer));
      }
    }
    pictures.keep_only(clips);
    movie.add_picture(reinterpret_cast<const std::uint8_t*>(screen.draw(frame).constData()));

    const std::int64_t until = (number + 1) * kSampleRate / fps;
    sound.resize(static_cast<std::size_t>(until - heard) * 2);
    mixer.render(heard, sound.data(), until - heard);
    movie.add_sound(sound.data(), until - heard);
    heard = until;
  }
  movie.finish();
  on_progress(1);
  return true;
}

}  // namespace

bool export_video(const ExportRequest& request, const std::function<bool(double)>& on_progress) {
  std::filesystem::path part = request.output;
  part += ".part";
  std::error_code ignored;
  try {
    if (!write_movie(request, part, on_progress)) {
      std::filesystem::remove(part, ignored);
      return false;
    }
    std::filesystem::rename(part, request.output);
  } catch (const std::filesystem::filesystem_error&) {
    std::filesystem::remove(part, ignored);
    throw std::runtime_error("the video could not be saved there");
  } catch (...) {
    std::filesystem::remove(part, ignored);
    throw;
  }
  return true;
}

}  // namespace editor
