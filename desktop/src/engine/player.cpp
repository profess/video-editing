#include "engine/player.hpp"

#include <algorithm>
#include <optional>
#include <utility>

namespace editor {
namespace {

/// How far to decode ahead while playing. Covers a hiccup without filling the memory.
constexpr std::int64_t kAheadUs = 300'000;

MediaFacts video_facts(const std::filesystem::path& file) {
  MediaFacts facts = probe(file);
  if (!facts.has_video) throw MediaError("the file has no video");
  return facts;
}

}  // namespace

Player::Player(const std::filesystem::path& file, std::function<void()> on_picture)
    : facts_(video_facts(file)),
      sound_(facts_.has_audio ? std::optional(file) : std::nullopt),
      video_(file, std::move(on_picture)) {
  video_.want(0, 0);
}

void Player::play() {
  if (playing_) return;
  if (paused_us_ >= duration_us()) paused_us_ = 0;
  video_.want(nominal_time_us(paused_us_, rate()), kAheadUs);
  sound_.start(paused_us_);
  playing_ = true;
}

void Player::pause() {
  if (!playing_) return;
  sound_.stop();
  playing_ = false;
  paused_us_ = std::min(sound_.position_us(), duration_us());
  video_.want(nominal_time_us(paused_us_, rate()), 0);
}

void Player::seek(std::int64_t us) {
  us = std::clamp<std::int64_t>(us, 0, duration_us());
  if (playing_) {
    sound_.stop();
    playing_ = false;
    paused_us_ = us;
    play();
    return;
  }
  paused_us_ = us;
  video_.want(nominal_time_us(us, rate()), 0);
}

std::int64_t Player::position_us() const {
  return playing_ ? std::min(sound_.position_us(), duration_us()) : paused_us_;
}

VideoSource::Shown Player::current() {
  const std::int64_t us = nominal_time_us(position_us(), rate());
  if (playing_) video_.want(us, kAheadUs);
  return video_.picture_at(us);
}

}  // namespace editor
