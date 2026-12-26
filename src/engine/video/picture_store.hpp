// Decoded pictures around the playhead, and which of them to show at a time.
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>

#include "engine/video/picture.hpp"

namespace editor {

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

  /// Whether pictures from `us` on take nearly all the room.
  bool is_full_after(std::int64_t us) const;

  /// Drops the pictures farthest from `around` until no more than the allowed number are left.
  /// `forward`, while playing: first those that were shown already. Otherwise a small store drops
  /// the picture it just got, and it is decoded again and again.
  void trim(std::int64_t around, bool forward = false);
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
