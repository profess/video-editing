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
#include "engine/drawing/offscreen.hpp"
#include "engine/sound/mixer.hpp"
#include "engine/video/frame_times.hpp"
#include "engine/video/source_pool.hpp"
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
      : request_(request), facts_(facts) {}

  LayerPicture get(const VideoLayer& layer) {
    if (facts_.at(layer.asset_id).is_still) return with(layer, still(layer.asset_id), 0);
    auto& source = sources_[decoder_id(layer.clip_id, layer.round)];
    try {
      if (!source) {
        source =
            std::make_unique<VideoSource>(request_.files.at(layer.asset_id), kPictures, [this] {
              const std::scoped_lock lock(mutex_);
              changed_.notify_all();
            });
      }
    } catch (const std::exception& error) {
      fail(layer.asset_id, error.what());
    }
    const std::int64_t us = frame_time_us(layer.source_frame, facts_.at(layer.asset_id).rate);
    if (layer.backwards) {
      source->want_before(us,
                          frame_time_us(step_backwards(kPictures), facts_.at(layer.asset_id).rate));
    } else {
      source->want(us, kAheadUs);
    }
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
  void keep_only(const std::set<std::string>& decoders) {
    std::erase_if(sources_, [&](const auto& entry) { return !decoders.contains(entry.first); });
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
  std::mutex mutex_;
  std::condition_variable changed_;
  std::map<std::string, Picture> stills_;  // by asset id
  std::set<std::string> stills_used_;
  std::map<std::string, std::unique_ptr<VideoSource>> sources_;  // by clip id; closed first
};

/// The mixer plays unreadable files as silence, which must not happen unnoticed here.
void check_sound(const ExportRequest& request, const AudioPlan& plan) {
  std::set<std::string> seen;
  for (const AudioPlanEntry& entry : plan.entries) {
    if (!seen.insert(entry.asset_id).second) continue;
    try {
      const SoundReader reader(request.files.at(entry.asset_id));
    } catch (const std::exception& error) {
      throw std::runtime_error(find_asset(request.assets, entry.asset_id)->original_filename +
                               ": " + error.what());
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
  check_sound(request, plan);

  Offscreen screen(width, height);
  MovieWriter movie(path, {.width = width, .height = height, .fps = fps, .quality = kQuality});
  Mixer mixer(plan, request.files);
  ExactPictures pictures(request, facts);
  std::vector<float> sound;
  std::int64_t heard = 0;
  for (std::int64_t number = 0; number < frames; ++number) {
    if (!on_progress(static_cast<double>(number) / static_cast<double>(frames))) return false;
    PreviewFrame frame{.width = width, .height = height, .exact = true, .complete = true};
    std::set<std::string> decoders;
    // Both of a loop, or the one for the next round would be closed.
    const auto use = [&](const VideoLayer& video) {
      for (const int round : {0, 1}) decoders.insert(decoder_id(video.clip_id, round));
    };
    for (const SceneLayer& layer : scene_at(document, number, facts)) {
      if (const auto* video = std::get_if<VideoLayer>(&layer)) {
        use(*video);
        frame.layers.emplace_back(pictures.get(*video));
      } else if (const auto* transition = std::get_if<TransitionLayer>(&layer)) {
        use(transition->before);
        use(transition->after);
        frame.layers.emplace_back(TransitionPicture{.before = pictures.get(transition->before),
                                                    .after = pictures.get(transition->after),
                                                    .code = transition->code,
                                                    .progress = transition->progress,
                                                    .angle = transition->angle});
      } else if (const auto* solid = std::get_if<SolidLayer>(&layer)) {
        frame.layers.emplace_back(*solid);
      } else if (const auto* shape = std::get_if<ShapeLayer>(&layer)) {
        frame.layers.emplace_back(*shape);
      } else {
        frame.layers.emplace_back(std::get<TextLayer>(layer));
      }
    }
    pictures.keep_only(decoders);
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
