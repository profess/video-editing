#include "engine/video/still_store.hpp"

#include <algorithm>
#include <exception>
#include <utility>

#include "media/still.hpp"

namespace editor {
namespace {

constexpr std::ptrdiff_t kSpare = 4;

}  // namespace

StillStore::StillStore(std::function<void()> on_change)
    : on_change_(std::move(on_change)), thread_([this] { work(); }) {}

StillStore::~StillStore() {
  {
    const std::scoped_lock lock(mutex_);
    stop_ = true;
  }
  wanted_.notify_one();
  thread_.join();
}

std::optional<Picture> StillStore::get(const std::string& asset_id,
                                       const std::filesystem::path& path) {
  const std::scoped_lock lock(mutex_);
  Slot& slot = slots_[asset_id];
  slot.used = ++clock_;
  if (slot.path != path) {  // new, or the file was located
    slot = {.path = path, .used = clock_};
    wanted_.notify_one();
  }
  return slot.picture;
}

std::string StillStore::error(const std::string& asset_id) const {
  const std::scoped_lock lock(mutex_);
  const auto slot = slots_.find(asset_id);
  return slot == slots_.end() ? std::string() : slot->second.error;
}

void StillStore::trim() {
  const std::scoped_lock lock(mutex_);
  const auto is_spare = [&](const auto& slot) { return slot.second.used <= trimmed_; };
  while (std::ranges::count_if(slots_, is_spare) > kSpare) {
    slots_.erase(
        std::ranges::min_element(slots_, {}, [](const auto& slot) { return slot.second.used; }));
  }
  trimmed_ = clock_;
}

void StillStore::work() {
  std::unique_lock lock(mutex_);
  while (true) {
    /// What was asked for last is read first.
    const auto next = [&] {
      auto newest = slots_.end();
      for (auto slot = slots_.begin(); slot != slots_.end(); ++slot) {
        if (slot->second.picture || !slot->second.error.empty()) continue;
        if (newest == slots_.end() || slot->second.used > newest->second.used) newest = slot;
      }
      return newest;
    };
    wanted_.wait(lock, [&] { return stop_ || next() != slots_.end(); });
    if (stop_) return;
    const auto [asset_id, wanted] = *next();
    lock.unlock();
    std::optional<Picture> picture;
    std::string error;
    try {
      picture = Picture{.pixels = read_still(wanted.path, kStillLongest)};
    } catch (const std::exception& why) {
      error = why.what();
    }
    lock.lock();
    const auto found = slots_.find(asset_id);
    if (found != slots_.end() && found->second.path == wanted.path) {
      found->second.picture = std::move(picture);
      found->second.error = std::move(error);
    }
    lock.unlock();
    on_change_();
    lock.lock();
  }
}

}  // namespace editor
