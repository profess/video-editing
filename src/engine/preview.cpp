#include "engine/preview.hpp"

#include <algorithm>
#include <utility>

#include "document/generic.hpp"
#include "document/masks.hpp"
#include "document/properties.hpp"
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
                                       std::int64_t us, const VideoSource::Shown& shown) {
  const SourcePool::Entry entry =
      pool_.get(outline_key(layer.clip_id), outline.path, kOutlinePictures);
  if (!entry.source) return {};
  const MadeFile* made = made_for(layer.clip_id);
  entry.source->want(outline_time_us(us, made, outline), playing_ ? ahead(layer.speed_percent) : 0);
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
      const std::int64_t start = first_frame(*clips, i, fps, min_ms);
      const std::int64_t wait = start * kSecond / fps - now;
      if (wait <= 0 || wait > kOpenAheadUs) continue;
      const auto file = files_.find(clip.asset_id);
      if (file == files_.end()) continue;
      const SourceFacts& facts = facts_.at(clip.asset_id);
      if (facts.is_still) {
        stills_.get(clip.asset_id, file->second);
        continue;
      }
      in_use.insert(clip.id);
      const MadeFile* made = made_for(clip.id);
      const auto entry = pool_.get(clip.id, made ? made->path : file->second,
                                   pictures_for(facts.width, facts.height));
      const std::int64_t us =
          picture_time_us(source_frame(clip, start, fps, facts), 0, facts.rate, made, false);
      if (entry.source) entry.source->want(us, ahead(speed_percent(clip)));
      const MadeFile* outline = has_person(clip) ? outline_for(clip.id) : nullptr;
      if (!outline) continue;
      const std::string key = outline_key(clip.id);
      in_use.insert(key);
      const auto second = pool_.get(key, outline->path, kOutlinePictures);
      if (second.source) {
        second.source->want(outline_time_us(us, made, *outline), ahead(speed_percent(clip)));
      }
    }
  }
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
    auto& video = std::get<VideoLayer>(*layer);
    const auto file = files_.find(video.asset_id);
    if (file == files_.end()) continue;  // missing: nothing is drawn
    const SourceFacts& facts = facts_.at(video.asset_id);
    const bool hides = video.transparent_permille == 0 && covers(video, frame.width, frame.height);
    const auto show = [&](Picture picture, int rotation, std::optional<Picture> person = {}) {
      frame.layers.emplace_back(LayerPicture{.place = video.place,
                                             .rotation = rotation,
                                             .picture = std::move(picture),
                                             .look = video.look,
                                             .mask = video.mask,
                                             .effects = video.effects,
                                             .source_ms = video.source_ms,
                                             .person = std::move(person)});
    };
    if (facts.is_still) {
      std::optional<Picture> picture = stills_.get(video.asset_id, file->second);
      if (const std::string error = stills_.error(video.asset_id); !error.empty()) {
        errors_[video.asset_id] = error;
        continue;
      }
      if (picture) {
        show(std::move(*picture), 0);
      } else {
        frame.exact = frame.complete = false;
      }
      if (hides) break;
      continue;
    }
    const MadeFile* outline = outline_for(video.clip_id);
    // Before the file is opened: nothing of it can be seen.
    if (!outline && !without_outline(video)) continue;
    in_use.insert(video.clip_id);
    const auto open = [&](const MadeFile* made) {
      return pool_.get(video.clip_id, made ? made->path : file->second,
                       pictures_for(facts.width, facts.height));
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
      const std::string key = outline_key(video.clip_id);
      in_use.insert(key);
      const std::string why = error_of(pool_.get(key, outline->path, kOutlinePictures));
      if (!why.empty()) {  // then as if there were none
        unreadable_.insert(outline->path);
        outline_errors_[video.clip_id] = why;
        outline = nullptr;
      }
    }
    if (!outline && !without_outline(video)) continue;
    const std::string error = error_of(entry);
    if (!error.empty()) {
      errors_[video.asset_id] = error;
      continue;
    }
    if (entry.source) {
      const std::int64_t us = picture_time_us(video.source_frame, video.source_ms, facts.rate, made,
                                              smooth_.contains(video.clip_id));
      entry.source->want(us, playing_ ? ahead(video.speed_percent) : 0);
      VideoSource::Shown shown = entry.source->picture_at(us);
      const bool with_person = outline && shows_person(video);
      VideoSource::Shown person;
      if (with_person) person = outline_at(video, *outline, us, shown);
      frame.exact = frame.exact && shown.exact && (!with_person || person.exact);
      if (shown.picture && (!with_person || person.picture)) {
        show(std::move(*shown.picture), entry.source->rotation(), std::move(person.picture));
        if (hides) break;
        continue;
      }
    }
    frame.exact = false;
    frame.complete = false;
    if (hides) break;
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
