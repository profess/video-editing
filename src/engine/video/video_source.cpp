#include "engine/video/video_source.hpp"

#include <algorithm>
#include <exception>
#include <stdexcept>
#include <utility>

namespace editor {
namespace {

/// Without a list of key frames, a jump farther than this seeks instead of decoding on.
constexpr std::int64_t kFarUs = 2'000'000;

}  // namespace

VideoSource::VideoSource(const std::filesystem::path& path, std::size_t max_pictures,
                         std::function<void()> on_picture)
    : decoder_(path),
      rotation_(decoder_.rotation()),
      in_hardware_(decoder_.in_hardware()),
      on_picture_(std::move(on_picture)),
      store_(max_pictures),
      thread_([this] { work(); }) {}

VideoSource::~VideoSource() {
  {
    const std::scoped_lock lock(mutex_);
    stop_ = true;
  }
  wanted_changed_.notify_one();
  thread_.join();
}

void VideoSource::want(std::int64_t us, std::int64_t ahead_us) {
  {
    const std::scoped_lock lock(mutex_);
    want_us_ = us;
    ahead_us_ = ahead_us;
    from_us_.reset();
  }
  wanted_changed_.notify_one();
}

void VideoSource::want_before(std::int64_t us, std::int64_t behind_us) {
  {
    const std::scoped_lock lock(mutex_);
    if (!from_us_ || us > want_us_ || us < *from_us_) {
      from_us_ = us - behind_us;
    } else if (us - *from_us_ < behind_us) {
      *from_us_ -= behind_us;
    }
    from_us_ = std::max<std::int64_t>(*from_us_, 0);
    want_us_ = us;
    ahead_us_ = 0;
  }
  wanted_changed_.notify_one();
}

void VideoSource::set_max_pictures(std::size_t max_pictures) {
  const std::scoped_lock lock(mutex_);
  store_.set_max(max_pictures);
}

VideoSource::Shown VideoSource::picture_at(std::int64_t us) const {
  const std::scoped_lock lock(mutex_);
  const PictureStore::Match match = store_.closest(us);
  if (!match.picture) return {};
  return {*match.picture, match.exact};
}

std::string VideoSource::error() const {
  const std::scoped_lock lock(mutex_);
  return error_;
}

void VideoSource::work() {
  try {
    while (true) {
      std::int64_t gap = 0;
      {
        std::unique_lock lock(mutex_);
        std::optional<std::int64_t> found;
        wanted_changed_.wait(lock, [&] {
          if (stop_) return true;
          if (from_us_) {
            found = store_.first_gap(*from_us_, want_us_);
            return found.has_value();
          }
          found = store_.first_gap(want_us_, want_us_ + ahead_us_);
          // Decoding more than fits would drop pictures just to decode them again.
          if (found && *found > want_us_ && store_.is_full_between(want_us_, want_us_ + ahead_us_))
            found.reset();
          return found.has_value();
        });
        if (stop_ || !found) return;
        gap = *found;
      }
      decode_towards(gap);
      on_picture_();
    }
  } catch (const std::exception& error) {
    {
      const std::scoped_lock lock(mutex_);
      error_ = error.what();
    }
    on_picture_();
  }
}

/// Decodes one picture on the way to `us`, after a seek if that is the shorter way.
void VideoSource::decode_towards(std::int64_t us) {
  bool go_on = position_ && us > *position_;  // else it was dropped from the store, or lies before
  if (go_on && us > sought_us_) {
    const auto key = decoder_.key_frame_before(us);
    go_on = key ? *key <= *position_ : us - *position_ < kFarUs;
  }

  std::optional<Picture> picture;
  if (go_on) {
    picture = decoder_.next();
  } else {
    // A file can name a key frame that only shows later than asked; then start further back.
    std::int64_t from = us;
    for (std::int64_t back = 1'000'000;; back *= 2) {
      decoder_.seek(from);
      picture = decoder_.next();
      if (from == 0 || (picture && picture->us <= us)) break;
      from = std::max<std::int64_t>(us - back, 0);
    }
    sought_us_ = us;
    position_.reset();
    const std::scoped_lock lock(mutex_);
    if (picture && from == 0) store_.mark_first(picture->us);
  }

  const std::scoped_lock lock(mutex_);
  if (!picture) {
    if (!position_) throw std::runtime_error("the file has no pictures");
    store_.mark_last(*position_);
    return;
  }
  const std::int64_t time = picture->us;
  store_.add(std::move(*picture), position_);
  position_ = time;
  if (!from_us_) {
    store_.trim(want_us_, ahead_us_ > 0);
  } else if (!store_.trim_to_range(*from_us_, want_us_)) {
    // More pictures than an even rate has. Without this they would be decoded again and again.
    from_us_ = (*from_us_ + want_us_) / 2;
  }
}

}  // namespace editor
