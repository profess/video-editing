#include "engine/preview.hpp"

#include <algorithm>
#include <utility>

#include "document/generic.hpp"
#include "document/masks.hpp"
#include "document/properties.hpp"
#include "document/time_map.hpp"
#include "engine/sound/mixer.hpp"
#include "engine/video/frame_times.hpp"
#include "engine/video/made_picture.hpp"

namespace editor {
namespace {

constexpr std::int64_t kSecond = 1'000'000;
/// How far to decode ahead while playing.
constexpr std::int64_t kAheadUs = 200'000;
/// How long before a clip begins its file is opened.
constexpr std::int64_t kOpenAheadUs = 1'500'000;
/// Playback counts as falling behind after this many seconds without the right picture.
constexpr double kBehind = 0.5;
/// While playing, an outline may be this far from its picture.
constexpr std::int64_t kOutlineOffUs = 100'000;

/// The file of a clip with a speed runs faster or slower than the clock.
constexpr std::int64_t ahead(int speed_percent) { return kAheadUs * speed_percent / 100; }

/// What can be shown of a layer without its outline; false if it is nothing. The background that
/// should be gone must not be seen.
bool without_outline(VideoLayer& layer) {
  if (layer.mask && layer.mask->person) return false;
  std::erase_if(layer.effects,
                [](const LayerEffect& effect) { return effect.mask && effect.mask->person; });
  return true;
}

/// How many pictures a clip may keep.
std::size_t room_for(bool backwards, const SourceFacts& facts) {
  return backwards ? pictures_backwards(facts.width, facts.height)
                   : pictures_for(facts.width, facts.height);
}
/// The same of its outline.
std::size_t outline_room(bool backwards, const SourceFacts& facts) {
  return backwards ? room_for(true, facts) : kOutlinePictures;
}

/// Asks for what comes next while playing. The decoder keeps `room` pictures.
void want_next(VideoSource& source, std::int64_t us, bool backwards, int speed_percent,
               std::size_t room, Rate rate) {
  if (backwards) {
    source.want_before(us, frame_time_us(step_backwards(room), rate));
  } else {
    source.want(us, ahead(speed_percent));
  }
}

}  // namespace

Preview::Preview(std::function<void()> on_change)
    : pool_(on_change), stills_(std::move(on_change)) {}

void Preview::set_project(ProjectDocument document, const std::vector<AssetInfo>& assets,
                          MediaFiles files, MadeByClip made) {
  const Ms at = position();
  document_ = std::move(document);
  facts_ = facts_of(assets);
  files_ = std::move(files);
  made_ = std::move(made);
  unreadable_.clear();
  outline_errors_.clear();
  smooth_ = smooth_clips(document_);
  duration_ = duration_ms(document_);
  at_ = std::min(at, duration_);
  if (!playing_) return;
  playing_ = false;
  play();
}

void Preview::show(Ms at) {
  at_ = std::clamp<Ms>(at, 0, duration_);
  if (!playing_) return;
  playing_ = false;
  play();
}

void Preview::play() {
  if (playing_) return;
  if (!sound_) sound_ = std::make_unique<SoundOutput>();
  sound_->set_feed(mixed_sound(audio_plan(document_, facts_), files_, made_));
  sound_->start(at_ * 1000);
  exact_at_ = SoundOutput::now();
  playing_ = true;
}

void Preview::pause() {
  if (!playing_) return;
  at_ = position();
  sound_->stop();
  playing_ = false;
}

std::int64_t Preview::position_us() const {
  return playing_ ? std::min(sound_->position_us(), duration_ * 1000) : at_ * 1000;
}

Ms Preview::position() const { return position_us() / 1000; }

bool Preview::falling_behind() const {
  return playing_ && SoundOutput::now() - exact_at_ > kBehind;
}

const MadeFile* Preview::made_for(const std::string& clip_id) const {
  const MadeFile* made = made_picture(made_, clip_id);
  return made && !unreadable_.contains(made->path) ? made : nullptr;
}

const MadeFile* Preview::outline_for(const std::string& clip_id) const {
  const auto made = made_.find(clip_id);
  if (made == made_.end()) return nullptr;
  const std::optional<MadeFile>& outline = made->second.person;
  // It was found in the made picture, so it doesn't fit the original.
  if (made->second.picture && !made_for(clip_id)) return nullptr;
  return outline && !unreadable_.contains(outline->path) ? &*outline : nullptr;
}

VideoSource::Shown Preview::outline_at(const VideoLayer& layer, const MadeFile& outline,
                                       std::int64_t us, const VideoSource::Shown& shown,
                                       const SourceFacts& facts) {
  const std::size_t room = outline_room(layer.ever_backwards, facts);
  const SourcePool::Entry entry =
      pool_.get(outline_key(decoder_id(layer.clip_id, layer.round)), outline.path, room);
  if (!entry.source) return {};
  const MadeFile* made = made_for(layer.clip_id);
  const std::int64_t wanted = outline_time_us(us, made, outline);
  if (playing_) {
    want_next(*entry.source, wanted, layer.backwards, layer.speed_percent, room, facts.rate);
  } else {
    entry.source->want(wanted, 0);
  }
  if (!shown.picture) return {};
  const std::int64_t at = outline_time_us(shown.picture->us, made, outline);
  VideoSource::Shown found = entry.source->picture_at(at);
  // One of another moment would cut the picture out along the wrong edge.
  if (found.picture && !found.exact &&
      (!playing_ || std::abs(found.picture->us - at) > kOutlineOffUs)) {
    found.picture.reset();
  }
  return found;
}

void Preview::prepare(const Clip& clip, std::int64_t frame, const std::filesystem::path& file,
                      const SourceFacts& facts, std::set<std::string>& in_use) {
  const int fps = fps_of(document_);
  const Motion motion = motion_at(clip, frame, fps);
  const std::string id = decoder_id(clip.id, motion.round);
  in_use.insert(id);
  const std::size_t room = room_for(runs_backwards(clip), facts);
  const MadeFile* made = made_for(clip.id);
  const auto entry = pool_.get(id, made ? made->path : file, room);
  const std::int64_t us =
      picture_time_us(source_frame(clip, frame, fps, facts), 0, facts.rate, made, false);
  const auto want = [&](const SourcePool::Entry& from, std::int64_t at, std::size_t pictures) {
    if (!from.source) return;
    want_next(*from.source, at, motion.backwards, motion.speed_percent, pictures, facts.rate);
  };
  want(entry, us, room);
  const MadeFile* outline = has_person(clip) ? outline_for(clip.id) : nullptr;
  if (!outline) return;
  const std::string key = outline_key(id);
  in_use.insert(key);
  const std::size_t outlines = outline_room(runs_backwards(clip), facts);
  want(pool_.get(key, outline->path, outlines), outline_time_us(us, made, *outline), outlines);
}

/// Opens the files of clips that begin soon and decodes their first pictures. Reads their stills.
void Preview::prepare_upcoming(std::int64_t now, std::set<std::string>& in_use) {
  const int fps = fps_of(document_);
  const Ms min_ms = min_duration_ms(document_);
  for (const Track& track : document_.tracks) {
    const std::vector<Clip>* clips = clips_of(track);
    if (!clips || !is_video(track)) continue;
    for (std::size_t i = 0; i < clips->size(); ++i) {
      const Clip& clip = (*clips)[i];
      if (is_disabled(clip)) continue;
      std::int64_t start = first_frame(*clips, i, fps, min_ms);
      // While it plays, the next round of a loop is what begins soon.
      if (start * kSecond / fps <= now) {
        start = next_round(clip, now * fps / kSecond, fps).value_or(start);
      }
      const std::int64_t wait = start * kSecond / fps - now;
      if (wait <= 0 || wait > kOpenAheadUs) continue;
      const auto file = files_.find(clip.asset_id);
      if (file == files_.end()) continue;
      const SourceFacts& facts = facts_.at(clip.asset_id);
      if (facts.is_still) {
        stills_.get(clip.asset_id, file->second);
        continue;
      }
      prepare(clip, start, file->second, facts, in_use);
    }
  }
}

std::optional<LayerPicture> Preview::picture_of(VideoLayer video, PreviewFrame& frame,
                                                std::set<std::string>& in_use) {
  const auto file = files_.find(video.asset_id);
  if (file == files_.end()) return std::nullopt;  // missing
  const SourceFacts& facts = facts_.at(video.asset_id);
  const auto with = [&](Picture picture, int rotation, std::optional<Picture> person = {}) {
    return LayerPicture{.place = video.place,
                        .rotation = rotation,
                        .picture = std::move(picture),
                        .look = video.look,
                        .mask = video.mask,
                        .effects = video.effects,
                        .source_ms = video.source_ms,
                        .person = std::move(person)};
  };
  if (facts.is_still) {
    std::optional<Picture> picture = stills_.get(video.asset_id, file->second);
    if (const std::string error = stills_.error(video.asset_id); !error.empty()) {
      errors_[video.asset_id] = error;
      return std::nullopt;
    }
    if (picture) return with(std::move(*picture), 0);
    frame.exact = frame.complete = false;
    return std::nullopt;
  }
  const MadeFile* outline = outline_for(video.clip_id);
  // Before the file is opened: nothing of it can be seen.
  if (!outline && !without_outline(video)) return std::nullopt;
  const bool has_outline = outline && shows_person(video);
  for (const int round : {0, 1}) {
    const std::string id = decoder_id(video.clip_id, round);
    in_use.insert(id);
    if (has_outline) in_use.insert(outline_key(id));
  }
  const std::size_t room = room_for(video.ever_backwards, facts);
  const auto open = [&](const MadeFile* made) {
    return pool_.get(decoder_id(video.clip_id, video.round), made ? made->path : file->second,
                     room);
  };
  const auto error_of = [](const SourcePool::Entry& entry) {
    return entry.source ? entry.source->error() : entry.error;
  };
  const MadeFile* made = made_for(video.clip_id);
  SourcePool::Entry entry = open(made);
  if (made && !error_of(entry).empty()) {  // then the original, from now on
    unreadable_.insert(made->path);
    made = nullptr;
    entry = open(made);
    outline = outline_for(video.clip_id);
  }
  if (outline && shows_person(video)) {
    const std::string why =
        error_of(pool_.get(outline_key(decoder_id(video.clip_id, video.round)), outline->path,
                           outline_room(video.ever_backwards, facts)));
    if (!why.empty()) {  // then as if there were none
      unreadable_.insert(outline->path);
      outline_errors_[video.clip_id] = why;
      outline = nullptr;
    }
  }
  if (!outline && !without_outline(video)) return std::nullopt;
  const std::string error = error_of(entry);
  if (!error.empty()) {
    errors_[video.asset_id] = error;
    return std::nullopt;
  }
  if (entry.source) {
    const std::int64_t us =
        picture_time_us(video, facts.rate, made, smooth_.contains(video.clip_id));
    if (playing_) {
      want_next(*entry.source, us, video.backwards, video.speed_percent, room, facts.rate);
    } else {
      entry.source->want(us, 0);
    }
    VideoSource::Shown shown = entry.source->picture_at(us);
    const bool with_person = outline && shows_person(video);
    VideoSource::Shown person;
    if (with_person) person = outline_at(video, *outline, us, shown, facts);
    frame.exact = frame.exact && shown.exact && (!with_person || person.exact);
    if (shown.picture && (!with_person || person.picture)) {
      return with(std::move(*shown.picture), entry.source->rotation(), std::move(person.picture));
    }
  }
  frame.exact = frame.complete = false;
  return std::nullopt;
}

PreviewFrame Preview::current() {
  PreviewFrame frame{.width = raw(document_.settings.width),
                     .height = raw(document_.settings.height),
                     .exact = true,
                     .complete = true};
  if (document_.tracks.empty()) return frame;
  const std::int64_t now = position_us();
  // While playing, a frame stays until the next one begins. A paused playhead is on a frame,
  // rounded to a millisecond.
  std::int64_t number =
      playing_ ? now * fps_of(document_) / kSecond : project_frame(at_, fps_of(document_));
  // At the end the last frame stays.
  number =
      std::clamp<std::int64_t>(number, 0, std::max<std::int64_t>(frame_count(document_), 1) - 1);

  std::vector<SceneLayer> layers = scene_at(document_, number, facts_);
  std::set<std::string> in_use;
  errors_.clear();
  // From the top down, to stop at a picture that hides everything below it.
  for (auto layer = layers.rbegin(); layer != layers.rend(); ++layer) {
    if (auto* text = std::get_if<TextLayer>(&*layer)) {
      frame.layers.emplace_back(std::move(*text));
      continue;
    }
    if (auto* shape = std::get_if<ShapeLayer>(&*layer)) {
      frame.layers.emplace_back(std::move(*shape));
      continue;
    }
    if (const auto* solid = std::get_if<SolidLayer>(&*layer)) {
      frame.layers.emplace_back(*solid);
      continue;
    }
    if (const auto* transition = std::get_if<TransitionLayer>(&*layer)) {
      // Never stops here: what lies below may be seen in the middle of it.
      frame.layers.emplace_back(
          TransitionPicture{.before = picture_of(transition->before, frame, in_use),
                            .after = picture_of(transition->after, frame, in_use),
                            .code = transition->code,
                            .progress = transition->progress,
                            .angle = transition->angle});
      continue;
    }
    const auto& video = std::get<VideoLayer>(*layer);
    if (auto picture = picture_of(video, frame, in_use)) {
      frame.layers.emplace_back(std::move(*picture));
    } else if (!files_.contains(video.asset_id) || errors_.contains(video.asset_id)) {
      continue;  // nothing is drawn, so what lies below is seen
    }
    if (video.transparent_permille == 0 && covers(video, frame.width, frame.height)) break;
  }
  std::ranges::reverse(frame.layers);
  if (playing_) prepare_upcoming(now, in_use);
  pool_.trim(in_use);
  stills_.trim();
  if (frame.exact) exact_at_ = SoundOutput::now();
  if (on_frame_) on_frame_(number, frame.exact);
  return frame;
}

}  // namespace editor
