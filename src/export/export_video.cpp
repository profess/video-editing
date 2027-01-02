#include "export/export_video.hpp"

#include <QImage>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>

#include "document/generic.hpp"
#include "document/made_needs.hpp"
#include "engine/drawing/offscreen.hpp"
#include "engine/sound/mixer.hpp"
#include "engine/sound/sound_filter.hpp"
#include "engine/video/frame_times.hpp"
#include "engine/video/made_picture.hpp"
#include "engine/video/source_pool.hpp"
#include "engine/video/video_source.hpp"
#include "export/caption_file.hpp"
#include "export/gif_writer.hpp"
#include "export/movie_writer.hpp"
#include "export/sound_writer.hpp"
#include "media/still.hpp"

namespace editor {
namespace {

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
    const std::string id = decoder_id(layer.clip_id, layer.round);
    VideoSource& source =
        open(id, layer.asset_id, made ? made->path : request_.files.at(layer.asset_id));
    const Rate rate = facts_.at(layer.asset_id).rate;
    const std::int64_t us = picture_time_us(layer, rate, made, smooth_.contains(layer.clip_id));
    const auto want = [&](VideoSource& from, std::int64_t at) {
      if (layer.backwards) {
        from.want_before(at, frame_time_us(step_backwards(kPictures), rate));
      } else {
        from.want(at, kAheadUs);
      }
    };
    want(source, us);
    if (!shows_person(layer)) {
      return with(layer, exact(source, us, layer.asset_id), source.rotation());
    }

    const auto entry = request_.made.find(layer.clip_id);
    const std::optional<MadeFile> found =
        entry == request_.made.end() ? std::nullopt : entry->second.person;
    if (!found) {
      fail(layer.asset_id, "the person in clip " + layer.clip_id + " isn't cut out yet");
    }
    const MadeFile& outline = *found;
    VideoSource& person = open(outline_key(id), layer.asset_id, outline.path);
    want(person, outline_time_us(us, made, outline));
    LayerPicture result = with(layer, exact(source, us, layer.asset_id), source.rotation());
    result.person =
        exact(person, outline_time_us(result.picture.us, made, outline), layer.asset_id);
    return result;
  }

  /// Closes the files of clips that are over, and forgets the stills that weren't used since the
  /// last call.
  void keep_only(const std::set<std::string>& decoders) {
    std::erase_if(sources_,
                  [&](const auto& entry) { return !decoders.contains(picture_key(entry.first)); });
    std::erase_if(stills_, [&](const auto& entry) { return !stills_used_.contains(entry.first); });
    stills_used_.clear();
  }

 private:
  VideoSource& open(const std::string& key, const std::string& asset_id,
                    const std::filesystem::path& file) {
    auto& source = sources_[key];
    try {
      if (!source) {
        source = std::make_unique<VideoSource>(file, kPictures, [this] {
          const std::scoped_lock lock(mutex_);
          changed_.notify_all();
        });
      }
    } catch (const std::exception& error) {
      fail(asset_id, error.what());
    }
    return *source;
  }

  /// Waits for the picture that belongs to the time.
  Picture exact(const VideoSource& source, std::int64_t us, const std::string& asset_id) {
    const auto until = std::chrono::steady_clock::now() + kPatience;
    while (true) {
      std::unique_lock lock(mutex_);
      VideoSource::Shown shown = source.picture_at(us);
      if (shown.exact && shown.picture) return std::move(*shown.picture);
      const std::string error = source.error();
      if (!error.empty()) fail(asset_id, error);
      if (std::chrono::steady_clock::now() > until) fail(asset_id, "it can't be decoded");
      changed_.wait_for(lock, std::chrono::milliseconds(20));
    }
  }

  static LayerPicture with(const VideoLayer& layer, Picture picture, int rotation) {
    return {.place = layer.place,
            .rotation = rotation,
            .picture = std::move(picture),
            .look = layer.look,
            .mask = layer.mask,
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
  std::map<std::string, std::unique_ptr<VideoSource>> sources_;  // by key; closed first
};

std::string name_of(const ExportRequest& request, const std::string& asset_id) {
  const AssetInfo* asset = find_asset(request.assets, asset_id);
  return asset ? asset->original_filename : asset_id;
}

/// A clip must not look or sound other than the user set it without being told.
void check_made(const ExportRequest& request) {
  auto smooth = clips_with_smooth_motion(request.document, request.assets);
  std::erase_if(smooth, [&](const std::string& id) {
    return !uses_made(request.options, request.document, id, MadeKind::picture);
  });
  if (!request.can_smooth_motion && !smooth.empty()) {
    throw std::runtime_error("smooth slow motion needs macOS 15.4; switch it off for " +
                             std::to_string(smooth.size()) +
                             (smooth.size() == 1 ? " clip" : " clips") + " to export");
  }
  for (const MadeNeed& need : made_needs(request.document, request.assets, true)) {
    // Even with the original the background must not be seen.
    const bool person = need.kind == MadeKind::person;
    if ((!person && request.use_original.contains(need.clip->id)) ||
        !uses_made(request.options, request.document, need.clip->id, need.kind)) {
      continue;
    }
    const auto made = request.made.find(need.clip->id);
    const bool sound = need.kind == MadeKind::sound;
    if (made != request.made.end() && (sound    ? made->second.sound
                                       : person ? made->second.person
                                                : made->second.picture)) {
      continue;
    }
    if (person) {
      throw std::runtime_error(name_of(request, need.clip->asset_id) + ": the person in clip " +
                               need.clip->id + " isn't cut out yet");
    }
    throw std::runtime_error(name_of(request, need.clip->asset_id) + ": the improved " +
                             (sound ? "sound" : "picture") + " of clip " + need.clip->id +
                             " isn't ready");
  }
}

/// The mixer plays unreadable files and impossible effects as silence, which must not happen
/// unnoticed here.
void check_sound(const ExportRequest& request, const AudioPlan& plan) {
  std::set<std::filesystem::path> seen;
  for (const AudioPlanEntry& entry : plan.entries) {
    const SoundChain chain = chain_of(entry);
    const auto made = request.made.find(entry.clip_id);
    try {
      const std::filesystem::path& file = made != request.made.end() && made->second.sound
                                              ? made->second.sound->path
                                              : request.files.at(entry.asset_id);
      if (!seen.insert(file).second && chain.filters.empty()) continue;
      const SoundReader reader(file);
      if (!chain.filters.empty()) const SoundFilter filter(chain, entry.rate, {});
    } catch (const std::exception& error) {
      throw std::runtime_error(name_of(request, entry.asset_id) + ": " + error.what());
    }
  }
}

/// Draws the project's frames in the size of the output.
class Frames {
 public:
  Frames(const ExportRequest& request, const Facts& facts, Size size)
      : document_(request.document),
        facts_(facts),
        size_(size),
        // Below half the size the drawer would skip pixels, and fine lines would flicker. So a
        // smaller output is drawn at twice its size, and four pixels become one.
        zoom_(size.width < raw(document_.settings.width) - 1 ? 2 : 1),
        pictures_(request, facts),
        screen_(size.width * zoom_, size.height * zoom_) {}

  /// Until the next call.
  const std::uint8_t* draw(std::int64_t number) {
    PreviewFrame frame{.width = raw(document_.settings.width),
                       .height = raw(document_.settings.height),
                       .exact = true,
                       .complete = true};
    std::set<std::string> decoders;
    // Both of a loop, or the one for the next round would be closed.
    const auto use = [&](const VideoLayer& video) {
      for (const int round : {0, 1}) decoders.insert(decoder_id(video.clip_id, round));
    };
    for (const SceneLayer& layer : scene_at(document_, number, facts_)) {
      if (const auto* video = std::get_if<VideoLayer>(&layer)) {
        use(*video);
        frame.layers.emplace_back(pictures_.get(*video));
      } else if (const auto* transition = std::get_if<TransitionLayer>(&layer)) {
        use(transition->before);
        use(transition->after);
        frame.layers.emplace_back(TransitionPicture{.before = pictures_.get(transition->before),
                                                    .after = pictures_.get(transition->after),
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
    pictures_.keep_only(decoders);
    drawn_ = screen_.draw(frame);
    if (zoom_ > 1) halve();
    return reinterpret_cast<const std::uint8_t*>(drawn_.constData());
  }

 private:
  /// In place: each pixel is written before or where its four are read.
  void halve() {
    auto* pixels = reinterpret_cast<std::uint8_t*>(drawn_.data());
    const std::size_t row = static_cast<std::size_t>(size_.width) * 2 * 4;
    std::uint8_t* to = pixels;
    for (int y = 0; y < size_.height; ++y) {
      const std::uint8_t* upper = pixels + 2 * static_cast<std::size_t>(y) * row;
      const std::uint8_t* lower = upper + row;
      for (int x = 0; x < size_.width; ++x, upper += 8, lower += 8, to += 4) {
        for (int c = 0; c < 4; ++c) {
          to[c] = static_cast<std::uint8_t>(
              (upper[c] + upper[c + 4] + lower[c] + lower[c + 4] + 2) / 4);
        }
      }
    }
  }

  const ProjectDocument& document_;
  const Facts& facts_;
  Size size_;
  int zoom_;
  ExactPictures pictures_;
  Offscreen screen_;
  QByteArray drawn_;
};

/// The captions, from the first frame on. Must be read before their track is hidden.
std::vector<Cue> cues_for(const ExportRequest& request, const FrameRange& frames) {
  const ExportOptions& options = request.options;
  if (options.captions == ExportOptions::Captions::none) return {};
  const int fps = fps_of(request.document);
  return cues_of(*find_track(request.document, options.caption_track),
                 frame_time(frames.first, fps), frame_time(frames.end, fps));
}

std::unique_ptr<Writer> writer_for(const ExportRequest& request, const std::filesystem::path& path,
                                   Size size, const FrameRange& frames,
                                   const std::vector<Cue>& cues) {
  const ExportOptions& options = request.options;
  const int fps = fps_of(request.document);
  if (options.kind == ExportOptions::Kind::sound) {
    return std::make_unique<SoundWriter>(path, options.sound);
  }
  if (options.kind == ExportOptions::Kind::gif) {
    return std::make_unique<GifWriter>(path, size, fps, frames.end - frames.first);
  }
  const bool inside = options.captions == ExportOptions::Captions::in_file;
  return std::make_unique<MovieWriter>(
      path,
      MovieWriter::Format{
          .size = size, .fps = fps, .codec = options.codec, .quality = options.quality},
      inside ? cues : std::vector<Cue>());
}

/// Returns false if it was told to stop.
bool write_output(const ExportRequest& request, const std::filesystem::path& path,
                  const std::vector<Cue>& cues, const std::function<bool(double)>& on_progress) {
  const ProjectDocument& document = request.document;
  const ExportOptions& options = request.options;
  const int fps = fps_of(document);
  const FrameRange range = frames_of(options, document);
  const Size size = output_size(document.settings, options.short_side);
  const Facts facts = facts_of(request.assets);

  if (options.kind == ExportOptions::Kind::picture) {
    check_made(request);
    if (!on_progress(0)) return false;
    Frames frames(request, facts, size);
    const QImage image(frames.draw(range.first), size.width, size.height, qsizetype{size.width} * 4,
                       QImage::Format_RGBX8888);
    if (!image.save(QString::fromStdString(path.string()), "PNG")) {
      throw std::runtime_error("the picture could not be saved there");
    }
    return on_progress(1), true;
  }

  const bool gif = options.kind == ExportOptions::Kind::gif;
  const bool sound_only = options.kind == ExportOptions::Kind::sound;
  const AudioPlan plan = gif ? AudioPlan{} : audio_plan(document, facts);
  check_made(request);
  check_sound(request, plan);
  std::optional<Frames> frames;
  if (!sound_only) frames.emplace(request, facts, size);
  const std::unique_ptr<Writer> writer = writer_for(request, path, size, range, cues);
  Mixer mixer(plan, request.files, request.made);
  std::vector<float> sound;
  const std::int64_t every = gif ? GifWriter::every(fps) : 1;
  std::int64_t heard = range.first * kSampleRate / fps;
  for (std::int64_t number = range.first; number < range.end; ++number) {
    if (!on_progress(static_cast<double>(number - range.first) /
                     static_cast<double>(range.end - range.first))) {
      return false;
    }
    if (frames && (number - range.first) % every == 0) writer->add_picture(frames->draw(number));
    if (gif) continue;
    const std::int64_t until = (number + 1) * kSampleRate / fps;
    sound.resize(static_cast<std::size_t>(until - heard) * 2);
    mixer.render(heard, sound.data(), until - heard);
    writer->add_sound(sound.data(), until - heard);
    heard = until;
  }
  writer->finish();
  on_progress(1);
  return true;
}

void write_captions(const std::filesystem::path& path, const ExportOptions& options,
                    const std::vector<Cue>& cues) {
  std::ofstream file(path, std::ios::binary);
  file << (options.captions == ExportOptions::Captions::srt ? to_srt(cues) : to_vtt(cues));
  file.close();
  if (!file) throw std::runtime_error("the captions could not be saved there");
}

std::filesystem::path part_of(std::filesystem::path path) { return path += ".part"; }

}  // namespace

std::filesystem::path caption_file_of(const std::filesystem::path& output,
                                      const ExportOptions& options) {
  using Captions = ExportOptions::Captions;
  if (options.captions != Captions::srt && options.captions != Captions::vtt) return {};
  std::filesystem::path path = output;
  return path.replace_extension(options.captions == Captions::srt ? ".srt" : ".vtt");
}

void check_export(const ProjectDocument& document, const std::vector<AssetInfo>& assets,
                  const ExportOptions& options) {
  check_options(options, document);
  if (options.kind != ExportOptions::Kind::sound) return;
  const FrameRange range = frames_of(options, document);
  const int fps = fps_of(document);
  const std::int64_t from = range.first * kSampleRate / fps;
  const std::int64_t to = range.end * kSampleRate / fps;
  if (std::ranges::none_of(
          audio_plan(document, facts_of(assets)).entries, [&](const AudioPlanEntry& entry) {
            return entry.start_sample < to && entry.start_sample + entry.length_samples > from;
          })) {
    throw std::runtime_error("There is no sound to export.");
  }
}

bool export_video(const ExportRequest& given, const std::function<bool(double)>& on_progress) {
  check_export(given.document, given.assets, given.options);
  ExportRequest request = given;
  const std::vector<Cue> cues = cues_for(request, frames_of(request.options, request.document));
  if (request.options.hide_caption_track) {
    if (Track* track = find_track(request.document, request.options.caption_track)) {
      track->visit([](auto& t) {
        if constexpr (requires { t.hidden; }) t.hidden = true;
      });
    }
  }
  const std::filesystem::path captions = caption_file_of(request.output, request.options);
  const std::filesystem::path part = part_of(request.output);
  const auto clean_up = [&] {
    std::error_code ignored;
    std::filesystem::remove(part, ignored);
    if (!captions.empty()) std::filesystem::remove(part_of(captions), ignored);
  };
  try {
    if (!captions.empty()) write_captions(part_of(captions), request.options, cues);
    if (!write_output(request, part, cues, on_progress)) {
      clean_up();
      return false;
    }
    std::filesystem::rename(part, request.output);
    if (!captions.empty()) std::filesystem::rename(part_of(captions), captions);
  } catch (const std::filesystem::filesystem_error&) {
    clean_up();
    throw std::runtime_error("the file could not be saved there");
  } catch (...) {
    clean_up();
    throw;
  }
  return true;
}

}  // namespace editor
