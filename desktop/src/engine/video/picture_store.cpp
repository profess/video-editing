#include "engine/video/picture_store.hpp"

#include <iterator>
#include <utility>

namespace editor {

void PictureStore::add(Picture picture, std::optional<std::int64_t> previous_us) {
  const std::int64_t us = picture.us;
  if (previous_us) {
    const auto previous = entries_.find(*previous_us);
    if (previous != entries_.end()) previous->second.next = us;
  }
  // Keeps what is known about the next one if the picture is decoded a second time.
  entries_[us].picture = std::move(picture);
}

PictureStore::Match PictureStore::closest(std::int64_t us) const {
  if (entries_.empty()) return {};
  const auto after = entries_.upper_bound(us);
  if (after == entries_.begin()) return {&after->second.picture, after->first == first_};
  const auto before = std::prev(after);
  const Entry& entry = before->second;
  if (before->first == us || before->first == last_) return {&entry.picture, true};
  const std::int64_t distance = us - before->first;
  if (entry.next && *entry.next - us >= distance) return {&entry.picture, true};
  if (after == entries_.end()) return {&entry.picture, false};
  if (entry.next == after->first) return {&after->second.picture, true};
  return {after->first - us < distance ? &after->second.picture : &entry.picture, false};
}

std::optional<std::int64_t> PictureStore::first_gap(std::int64_t from, std::int64_t to) const {
  const Match match = closest(from);
  if (!match.exact) return from;
  auto entry = entries_.find(match.picture->us);
  while (entry->first < to && entry->first != last_) {
    const auto next = std::next(entry);
    if (next == entries_.end() || entry->second.next != next->first) {
      return entry->second.next.value_or(entry->first + 1);
    }
    entry = next;
  }
  return std::nullopt;
}

bool PictureStore::is_full_after(std::int64_t us) const {
  const auto count = std::distance(entries_.lower_bound(us), entries_.end());
  return static_cast<std::size_t>(count) + 2 >= max_pictures_;
}

void PictureStore::trim(std::int64_t around, bool forward) {
  while (entries_.size() > max_pictures_) {
    const auto first = entries_.begin();
    const auto last = std::prev(entries_.end());
    const bool is_past = entries_.size() > 1 && std::next(first)->first <= around;
    const bool drop_first = (forward && is_past) || around - first->first > last->first - around;
    entries_.erase(drop_first ? entries_.begin() : last);
  }
}

}  // namespace editor
