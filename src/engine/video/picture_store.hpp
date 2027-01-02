// Decoded pictures around the playhead, and which of them to show at a time.
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>

#include "engine/video/picture.hpp"

namespace editor {

/// How many pictures a step back may have, if a store of this size plays backwards: two steps must
/// fit, and the picture on each side.
constexpr std::int64_t step_backwards(std::size_t max_pictures) {
  return max_pictures < 6 ? 1 : static_cast<std::int64_t>(max_pictures - 4) / 2;
}

class PictureStore {
 public:
  explicit PictureStore(std::size_t max_pictures) : max_pictures_(max_pictures) {}

  /// Adds a picture. `previous_us` is the time of the one right before it in the file, if known.
  void add(Picture picture, std::optional<std::int64_t> previous_us);
  /// The picture at this time is the file's first or last one.
  void mark_first(std::int64_t us) { first_ = us; }
  void mark_last(std::int64_t us) { last_ = us; }

  struct Match {
    const Picture* picture = nullptr;  // null if the store is empty
    /// It is the closest of the whole file, not only of the store. Of two that are equally close
    /// the earlier one counts.
    bool exact = false;
  };
  Match closest(std::int64_t us) const;

  /// The first time from `from` to `to` whose exact picture is missing, or null.
  std::optional<std::int64_t> first_gap(std::int64_t from, std::int64_t to) const;

  /// Whether pictures from `from` to `to` take nearly all the room. Later ones don't count: after a
  /// jump back they are still there, and make room when it is needed.
  bool is_full_between(std::int64_t from, std::int64_t to) const;

  /// Drops the pictures farthest from `around` until no more than the allowed number are left.
  /// `forward`, while playing: first those that were shown already. Otherwise a small store drops
  /// the picture it just got, and it is decoded again and again.
  void trim(std::int64_t around, bool forward = false);
  /// The same while playing backwards: pictures outside of `from` to `to` go first, those before it
  /// before those after it. False if a picture inside had to go, too: then it doesn't fit.
  bool trim_to_range(std::int64_t from, std::int64_t to);
  void set_max(std::size_t max_pictures) { max_pictures_ = max_pictures; }
  std::size_t size() const { return entries_.size(); }

 private:
  struct Entry {
    Picture picture;
    /// Time of the picture right after it in the file, if known.
    std::optional<std::int64_t> next;
  };
  std::map<std::int64_t, Entry> entries_;
  std::optional<std::int64_t> first_, last_;
  std::size_t max_pictures_;
};

}  // namespace editor
