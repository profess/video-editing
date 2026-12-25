#include "engine/playback_test/player.hpp"

#include <algorithm>
#include <optional>
#include <utility>

#include "engine/sound/mixer.hpp"

namespace editor {
namespace {

/// How far to decode ahead while playing. Covers a hiccup without filling the memory.
constexpr std::int64_t kAheadUs = 300'000;
/// Enough for a second of 4K60 around the playhead; about 750 MB at 8 bits.
constexpr std::size_t kPictures = 64;

MediaFacts video_facts(const std::filesystem::path& file) {
  MediaFacts facts = probe(file);
  if (!facts.has_video) throw MediaError("the file has no video");
  return facts;
}

/// The file's own sound.
SoundFeed file_sound(const std::filesystem::path& file, const MediaFacts& facts) {
  if (!facts.has_audio) return nullptr;
  const std::int64_t length = facts.duration_ms * (kSampleRate / 1000);
  return mixed_sound({.entries = {{.clip_id = "", .asset_id = "", .length_samples = length}},
                      .total_samples = length},
                     {{"", file}});
}

}  // namespace

Player::Player(const std::filesystem::path& file, std::function<void()> on_picture)
    : facts_(video_facts(file)),
      sound_(file_sound(file, facts_)),
      video_(file, kPictures, std::move(on_picture)) {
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
