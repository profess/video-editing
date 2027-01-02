#include "engine/video/source_pool.hpp"

#include <algorithm>
#include <exception>
#include <utility>

namespace editor {
namespace {

constexpr std::size_t kMaxFiles = 6;

std::size_t fitting(std::int64_t bytes, int width, int height, std::int64_t least,
                    std::int64_t most) {
  const std::int64_t picture = std::max<std::int64_t>(std::int64_t{width} * height * 3 / 2, 1);
  return static_cast<std::size_t>(std::clamp<std::int64_t>(bytes / picture, least, most));
}

}  // namespace

std::string decoder_id(const std::string& clip_id, int round) {
  return round % 2 == 0 ? clip_id : clip_id + ":again";
}

std::size_t pictures_for(int width, int height) {
  return fitting(150'000'000, width, height, 8, 48);
}

std::size_t pictures_backwards(int width, int height) {
  return fitting(500'000'000, width, height, 40, 128);
}

SourcePool::SourcePool(std::function<void()> on_change)
    : on_change_(std::move(on_change)), thread_([this] { work(); }) {}

SourcePool::~SourcePool() {
  {
    const std::scoped_lock lock(mutex_);
    stop_ = true;
  }
  work_changed_.notify_one();
  thread_.join();
}

SourcePool::Entry SourcePool::get(const std::string& clip_id, const std::filesystem::path& file,
                                  std::size_t max_pictures) {
  const std::scoped_lock lock(mutex_);
  Slot& slot = slots_[clip_id];
  slot.used = ++clock_;
  if (slot.file != file) {  // new, or the file was located
    if (slot.entry.source) to_close_.push_back(std::move(slot.entry.source));
    slot = {.file = file, .max_pictures = max_pictures, .used = clock_};
    work_changed_.notify_one();
  } else if (slot.max_pictures != max_pictures) {
    slot.max_pictures = max_pictures;
    if (slot.entry.source) slot.entry.source->set_max_pictures(max_pictures);
  }
  return slot.entry;
}

void SourcePool::trim(const std::set<std::string>& in_use) {
  const std::scoped_lock lock(mutex_);
  while (slots_.size() > kMaxFiles) {
    auto oldest = slots_.end();
    for (auto slot = slots_.begin(); slot != slots_.end(); ++slot) {
      if (in_use.contains(slot->first)) continue;
      if (oldest == slots_.end() || slot->second.used < oldest->second.used) oldest = slot;
    }
    if (oldest == slots_.end()) return;
    if (oldest->second.entry.source) to_close_.push_back(std::move(oldest->second.entry.source));
    slots_.erase(oldest);
    work_changed_.notify_one();
  }
}

void SourcePool::work() {
  std::unique_lock lock(mutex_);
  while (true) {
    /// What was asked for last is opened first.
    const auto next = [&] {
      auto newest = slots_.end();
      for (auto slot = slots_.begin(); slot != slots_.end(); ++slot) {
        const Slot& s = slot->second;
        if (s.entry.source || !s.entry.error.empty()) continue;
        if (newest == slots_.end() || s.used > newest->second.used) newest = slot;
      }
      return newest;
    };
    work_changed_.wait(lock, [&] { return stop_ || !to_close_.empty() || next() != slots_.end(); });
    if (stop_) return;
    if (const auto slot = next(); slot != slots_.end()) {
      const std::string clip_id = slot->first;
      const std::filesystem::path file = slot->second.file;
      const std::size_t max_pictures = slot->second.max_pictures;
      lock.unlock();
      Entry entry;
      try {
        entry.source = std::make_shared<VideoSource>(file, max_pictures, on_change_);
      } catch (const std::exception& error) {
        entry.error = error.what();
      }
      lock.lock();
      const auto found = slots_.find(clip_id);
      if (found != slots_.end() && found->second.file == file) {
        if (entry.source) entry.source->set_max_pictures(found->second.max_pictures);
        found->second.entry = std::move(entry);
      } else if (entry.source) {
        to_close_.push_back(std::move(entry.source));  // no longer wanted
      }
      lock.unlock();
      on_change_();
      lock.lock();
      continue;
    }
    std::vector<std::shared_ptr<VideoSource>> closing;
    closing.swap(to_close_);
    lock.unlock();
    closing.clear();
    lock.lock();
  }
}

}  // namespace editor
